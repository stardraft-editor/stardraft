#include "stardraft/mod_wires.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
#include <numeric>

#include "byteio.h"
#include "mod_disk.h"
#include "stardraft/game_data.h"
#include "stardraft/hd_assets.h"
#include "stardraft/media.h"
#include "stardraft/sprites.h"

namespace stardraft {

namespace fs = std::filesystem;
using moddisk::findPath, moddisk::readDisk, moddisk::utf8, moddisk::writeAll;

namespace {

using Color = std::array<uint8_t, 3>;
constexpr int kParts = 4, kOutside = 4, kInside = 5, kWhole = 6, kSmallCells = 6;
constexpr uint8_t kThere = 128;  // the alpha of a pixel that is there

// The colors of the cells in grpwire and tranwire, as the game's HD files have them (cells 0 to 5), and of the four shades.
constexpr Color kPlaces[kSmallCells] = {{52, 56, 65}, {65, 68, 76}, {60, 60, 60}, {60, 64, 73}, {35, 60, 101}, {13, 20, 35}};
constexpr Color kShades[kParts] = {{32, 24, 16}, {60, 44, 24}, {16, 16, 13}, {21, 20, 24}};
// The palette indices of the cells in the classic files.
constexpr uint8_t kPlaceIndex[kSmallCells] = {208, 211, 209, 210, 193, 192};
constexpr uint8_t kShadeIndex[kParts] = {216, 217, 218, 219};

int nearest(const uint8_t* c, const Color* colors, int n, int* distance = nullptr) {
    int best = 0, least = INT_MAX;
    for (int i = 0; i < n; ++i) {
        int d = 0;
        for (size_t k = 0; k < 3; ++k) d += (c[k] - colors[i][k]) * (c[k] - colors[i][k]);
        if (d < least) least = d, best = i;
    }
    if (distance) *distance = least;
    return best;
}

struct Box {
    int x0 = INT_MAX, y0 = INT_MAX, x1 = 0, y1 = 0;
    bool empty() const { return x1 <= x0; }
    void add(int x, int y) { x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x + 1), y1 = std::max(y1, y + 1); }
};
// The box in the cell of what the first `cells` cells have.
Box boxOf(const WireStrip& s, int cells) {
    Box b;
    for (int c = 0; c < std::min(cells, s.cells()); ++c)
        for (int y = 0; y < s.cellH; ++y)
            for (int x = 0; x < s.cellW; ++x)
                if (s.picture.at(c * s.cellW + x, y)[3]) b.add(x, y);
    return b;
}

void putCell(WireStrip& s, int cell, const ArtPicture& p) {
    for (int y = 0; y < s.cellH; ++y) std::copy_n(p.at(0, y), size_t(s.cellW) * 4, s.picture.at(cell * s.cellW, y));
}
// The same to the eye: a pixel that is not there has no color.
bool samePixels(const ArtPicture& a, const ArtPicture& b) {
    if (a.width != b.width || a.height != b.height) return false;
    for (size_t i = 0; i < a.rgba.size(); i += 4)
        if (a.rgba[i + 3] != b.rgba[i + 3] || (a.rgba[i + 3] && !std::equal(&a.rgba[i], &a.rgba[i + 3], &b.rgba[i]))) return false;
    return true;
}

void over(uint8_t* o, const uint8_t* c, int a) {  // c over o, straight alpha
    if (a <= 0) return;
    const int oa = o[3], na = a + oa * (255 - a) / 255;
    for (int k = 0; k < 3; ++k) o[k] = uint8_t((c[k] * a + o[k] * oa * (255 - a) / 255) / std::max(1, na));
    o[3] = uint8_t(na);
}

// Cell 6: the parts over the two outlines.
void drawWhole(WireStrip& s) {
    if (s.cells() <= kWhole) return;
    ArtPicture w = ArtPicture::blank(s.cellW, s.cellH);
    const Color outline{38, 61, 101}, dark{13, 21, 38};
    for (int c : {kInside, kOutside, 0, 1, 2, 3})
        for (int y = 0; y < s.cellH; ++y)
            for (int x = 0; x < s.cellW; ++x) {
                const uint8_t* p = s.picture.at(c * s.cellW + x, y);
                over(w.at(x, y), c == kInside ? dark.data() : c == kOutside ? outline.data() : p, p[3]);
            }
    putCell(s, kWhole, w);
}

// The drawing with its holes filled, as the alpha of a picture of one cell.
ArtPicture silhouette(const WireStrip& s) {
    const int w = s.cellW, h = s.cellH;
    std::vector<uint8_t> solid(size_t(w) * size_t(h));  // 1: a part has the pixel, 2: outside
    for (int c = 0; c < kParts; ++c)
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (s.picture.at(c * w + x, y)[3] >= kThere) solid[size_t(y) * size_t(w) + size_t(x)] = 1;
    std::vector<std::pair<int, int>> next;
    const auto go = [&](int x, int y) {
        if (x < 0 || y < 0 || x >= w || y >= h || solid[size_t(y) * size_t(w) + size_t(x)]) return;
        solid[size_t(y) * size_t(w) + size_t(x)] = 2, next.push_back({x, y});
    };
    for (int x = 0; x < w; ++x) go(x, 0), go(x, h - 1);
    for (int y = 0; y < h; ++y) go(0, y), go(w - 1, y);
    while (!next.empty()) {
        const auto [x, y] = next.back();
        next.pop_back();
        go(x + 1, y), go(x - 1, y), go(x, y + 1), go(x, y - 1);
    }
    ArtPicture out = ArtPicture::blank(w, h);
    for (size_t i = 0; i < solid.size(); ++i) std::fill_n(&out.rgba[i * 4], 4, uint8_t(solid[i] == 2 ? 0 : 255));
    return out;
}

// The outlines around the drawing, `ring` pixels each. `shape`: its silhouette (in the largest size: thin lines have gaps in a small one).
void drawOutlines(WireStrip& s, int ring, const ArtPicture& shape) {
    const int w = s.cellW, h = s.cellH;
    const ArtPicture mask = resizedPicture(shape, w, h);
    const auto solid = [&](int x, int y) {
        bool part = mask.at(x, y)[3] >= 100;
        for (int c = 0; c < kParts && !part; ++c) part = s.picture.at(c * w + x, y)[3] >= kThere;
        return part;
    };
    std::vector<uint8_t> is(size_t(w) * size_t(h));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) is[size_t(y) * size_t(w) + size_t(x)] = solid(x, y);
    ArtPicture inside = ArtPicture::blank(w, h), outside = inside;
    const int reach = 2 * ring;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            if (is[size_t(y) * size_t(w) + size_t(x)]) continue;
            int near2 = INT_MAX;
            for (int dy = -reach; dy <= reach; ++dy)
                for (int dx = -reach; dx <= reach; ++dx) {
                    const int px = x + dx, py = y + dy;
                    if (px >= 0 && py >= 0 && px < w && py < h && is[size_t(py) * size_t(w) + size_t(px)]) near2 = std::min(near2, dx * dx + dy * dy);
                }
            if (near2 > reach * reach) continue;
            uint8_t* o = (near2 <= ring * ring ? inside : outside).at(x, y);
            o[0] = o[1] = o[2] = o[3] = 255;
        }
    putCell(s, kOutside, outside), putCell(s, kInside, inside);
}
int ringOf(WireKind kind, int scale) { return kind == WireKind::Single ? std::max(1, scale * 3 / 4) : scale; }

// Whether a part's grays are bright lines on a darker fill: a picture with one color a part shows the lines only.
bool linesOnFill(const WireStrip& s) {
    size_t bright = 0, all = 0;
    for (int c = 0; c < kParts; ++c)
        for (int y = 0; y < s.cellH; ++y)
            for (int x = 0; x < s.cellW; ++x)
                if (const uint8_t* p = s.picture.at(c * s.cellW + x, y); p[3] >= kThere) ++all, bright += p[0] >= 170;
    return bright * 8 >= all && bright < all;
}
void keepLines(WireStrip& s) {
    if (s.shades || !linesOnFill(s)) return;
    for (int y = 0; y < s.cellH; ++y)
        for (int x = 0; x < kParts * s.cellW; ++x)
            if (uint8_t* p = s.picture.at(x, y); p[0] < 170) p[3] = 0;
}

// The cells of `from` in the size of `to`, for those with `take`: `to`'s other cells stay. `sharp`: a pixel is there or not, and in one cell only.
void scaleCells(const WireStrip& from, WireStrip& to, const std::array<bool, 8>& take, bool sharp) {
    const int cells = std::min({from.cells(), to.cells(), sharp ? kSmallCells : 8});
    std::vector<ArtPicture> small(static_cast<size_t>(cells));
    for (int c = 0; c < cells; ++c)
        if (take[size_t(c)]) small[size_t(c)] = resizedPicture(from.cell(c), to.cellW, to.cellH);
    if (sharp)
        for (int y = 0; y < to.cellH; ++y)
            for (int x = 0; x < to.cellW; ++x) {
                bool free = true;
                for (int c = 0; c < cells; ++c) free &= take[size_t(c)] || !to.picture.at(c * to.cellW + x, y)[3];
                // The part that covers the most of it; an outline only where no part is.
                int best = -1, most = 100;
                for (int c = 0; c < cells && free; ++c)
                    if (take[size_t(c)] && (c < kParts || best < 0))
                        if (const int a = small[size_t(c)].at(x, y)[3]; a >= most) best = c, most = a;
                for (int c = 0; c < cells; ++c)
                    if (take[size_t(c)]) std::fill_n(small[size_t(c)].at(x, y), 4, uint8_t(c == best ? 255 : 0));
            }
    for (int c = 0; c < cells; ++c)
        if (take[size_t(c)]) putCell(to, c, small[size_t(c)]);
}

// A picture of the old one's format in its place: the blocks with no change keep their bytes.
void setFrame(DdsGrp& g, int frame, const ArtPicture& now) {
    if (frame >= int(g.frames.size())) return g.set(frame, now);
    const DdsGrp::Frame was = g.frames[size_t(frame)];
    const ArtPicture old = g.picture(frame);
    DdsTexture t;
    if (old.width != now.width || old.height != now.height || !t.parse(was.dds)) return g.set(frame, now);
    const size_t block = t.blockBytes();
    const bool holes = t.format == DdsTexture::BC1;
    Bytes d = encodeDds(now, !holes, true, false);
    const int bw = (now.width + 3) / 4, bh = (now.height + 3) / 4;
    for (int by = 0; by < bh; ++by)
        for (int bx = 0; bx < bw; ++bx) {
            bool same = true;
            for (int y = by * 4; same && y < std::min(now.height, by * 4 + 4); ++y)
                for (int x = bx * 4; same && x < std::min(now.width, bx * 4 + 4); ++x) {
                    const uint8_t *a = old.at(x, y), *b = now.at(x, y);
                    same = a[3] == b[3] && (!a[3] || std::equal(a, a + 3, b));
                }
            const size_t at = 128 + (size_t(by) * size_t(bw) + size_t(bx)) * block;
            if (same) std::copy_n(was.dds.begin() + std::ptrdiff_t(at), block, d.begin() + std::ptrdiff_t(at));
        }
    std::copy_n(was.dds.begin(), 128, d.begin());
    g.frames[size_t(frame)].dds = std::move(d);
}

// A file's picture, without what the DDS has more than the frame says (its size goes in fours in some mods' files).
bool filePicture(const DdsGrp& g, int frame, ArtPicture& out, std::string& error) {
    out = {};
    if (frame < 0 || frame >= int(g.frames.size())) return error = "there is no wireframe " + std::to_string(frame), false;
    const DdsGrp::Frame& f = g.frames[size_t(frame)];
    DdsTexture t;
    if (!t.parse(f.dds) || t.width <= 0 || t.height <= 0 || t.width > 8192 || t.height > 8192) return error = "wireframe " + std::to_string(frame) + " has a picture of an unknown kind", false;
    ArtPicture p = g.picture(frame);
    if (f.width && f.height && (f.width < p.width || f.height < p.height)) {
        ArtPicture cut = ArtPicture::blank(std::min<int>(f.width, p.width), std::min<int>(f.height, p.height));
        for (int y = 0; y < cut.height; ++y) std::copy_n(p.at(0, y), size_t(cut.width) * 4, cut.at(0, y));
        p = std::move(cut);
    }
    out = std::move(p);
    return true;
}

// Another program that writes a file again changes the bytes of all of its pictures, and their colors by up to 54 of 255; a change of
// the drawing has a pixel with much more.
bool looksSame(const DdsGrp& a, const DdsGrp& b, int frame) {
    if (a.frames[size_t(frame)].dds == b.frames[size_t(frame)].dds) return true;
    ArtPicture p, q;
    std::string error;
    if (!filePicture(a, frame, p, error) || !filePicture(b, frame, q, error) || p.width != q.width || p.height != q.height) return false;
    for (size_t i = 0; i < p.rgba.size(); i += 4) {
        const int s = p.rgba[i + 3], t = q.rgba[i + 3];
        if (std::abs(s - t) > 64) return false;
        for (size_t c = 0; c < 3; ++c)
            if (std::abs(p.rgba[i + c] * s - q.rgba[i + c] * t) > 64 * 255) return false;
    }
    return true;
}

std::string gamePath(WireKind kind, int scale) {
    return std::string(scale == 2 ? "HD2\\" : scale == 1 ? "SD\\" : "") + "unit\\wirefram\\" + Wireframes::fileName(kind) + (scale ? ".dds.grp" : ".grp");
}
const char* scaleName(int scale) { return scale == 4 ? "hd" : scale == 2 ? "hd2" : "sd"; }
}  // namespace

bool WireStrip::drawn(int cell) const {
    if (cell < 0 || cell >= cells()) return false;
    for (int y = 0; y < cellH; ++y)
        for (int x = 0; x < cellW; ++x)
            if (picture.at(cell * cellW + x, y)[3]) return true;
    return false;
}

ArtPicture WireStrip::cell(int i) const {
    ArtPicture p = ArtPicture::blank(cellW, cellH);
    for (int y = 0; y < cellH; ++y) std::copy_n(picture.at(i * cellW, y), size_t(cellW) * 4, p.at(0, y));
    return p;
}

WireStrip wireStrip(WireKind kind, int scale, const ArtPicture& p, const WireStrip* sd) {
    WireStrip s;
    if (kind == WireKind::Single || scale == 1) {
        s.cellW = kind == WireKind::Single && scale != 1 ? p.height : p.width / kSmallCells, s.cellH = p.height;
        s.picture = p, s.fine = scale != 1;
        // (a guess: the file does not tell; ModWires asks the classic one)
        s.shades = sd ? sd->shades : s.drawn(1) && !s.outlined();
        return s;
    }
    // One picture: each pixel goes to the cell of its color.
    Color ten[kSmallCells + kParts];
    std::copy_n(kPlaces, kSmallCells, ten), std::copy_n(kShades, kParts, ten + kSmallCells);
    size_t places = 0, shades = 0;
    for (size_t i = 0; i < p.rgba.size(); i += 4)
        if (p.rgba[i + 3] >= kThere)
            if (const int n = nearest(&p.rgba[i], ten, kSmallCells + kParts); n < kParts) ++places;
            else if (n >= kSmallCells) ++shades;
    s.shades = shades > places;
    const Color shaded[kSmallCells] = {kShades[0], kShades[1], kShades[2], kShades[3], kPlaces[kOutside], kPlaces[kInside]};
    const Box b = sd ? boxOf(*sd, kSmallCells) : Box{};
    const auto fits = [&](int cell, int size) { return std::max(cell * scale, (size + 32 * scale - 1) / (32 * scale) * 32 * scale); };
    s.cellW = fits(sd ? sd->cellW : 32, p.width), s.cellH = fits(sd ? sd->cellH : 32, p.height);
    int left = (s.cellW - p.width) / 2 / scale * scale, top = (s.cellH - p.height) / 2 / scale * scale;
    if (!b.empty() && (b.x1 - b.x0) * scale == p.width && (b.y1 - b.y0) * scale == p.height) left = b.x0 * scale, top = b.y0 * scale;
    s.picture = ArtPicture::blank(s.cellW * kSmallCells, s.cellH);
    for (int y = 0; y < p.height; ++y)
        for (int x = 0; x < p.width; ++x)
            if (const uint8_t* c = p.at(x, y); c[3]) {
                uint8_t* o = s.picture.at(nearest(c, s.shades ? shaded : kPlaces, kSmallCells) * s.cellW + left + x, top + y);
                o[0] = o[1] = o[2] = 255, o[3] = c[3];
            }
    return s;
}

ArtPicture wireFilePicture(WireKind kind, int scale, const WireStrip& s) {
    if (kind == WireKind::Single || scale == 1) return s.picture;
    Box b = boxOf(s, kSmallCells);
    if (b.empty()) return {};
    b.x0 = b.x0 / scale * scale, b.y0 = b.y0 / scale * scale;
    b.x1 = std::min(s.cellW, (b.x1 + scale - 1) / scale * scale), b.y1 = std::min(s.cellH, (b.y1 + scale - 1) / scale * scale);
    ArtPicture p = ArtPicture::blank(b.x1 - b.x0, b.y1 - b.y0);
    for (int y = b.y0; y < b.y1; ++y)
        for (int x = b.x0; x < b.x1; ++x) {
            int best = -1, most = 0;
            for (int c = 0; c < kSmallCells; ++c)
                if (const int a = s.picture.at(c * s.cellW + x, y)[3]; a > most) best = c, most = a;
            if (best < 0) continue;
            uint8_t* o = p.at(x - b.x0, y - b.y0);
            const Color& c = s.shades && best < kParts ? kShades[best] : kPlaces[best];
            std::copy(c.begin(), c.end(), o), o[3] = uint8_t(most);
        }
    return p;
}

ArtPicture wireShown(const WireStrip& s, const std::array<uint8_t, 3>& part, bool shields, const WireColors& colors) {
    ArtPicture out = ArtPicture::blank(std::max(1, s.cellW), std::max(1, s.cellH));
    for (int cell : {kInside, kOutside, 0, 1, 2, 3}) {
        if (cell >= s.cells()) continue;
        const Color& tint = cell < kParts ? part : shields && (cell == kOutside || !s.fine) ? colors.shields : cell == kInside ? colors.dark : colors.outline;
        for (int y = 0; y < s.cellH; ++y)
            for (int x = 0; x < s.cellW; ++x) {
                const uint8_t* p = s.picture.at(cell * s.cellW + x, y);
                if (!p[3]) continue;
                const int gray = cell < kParts ? std::max({p[0], p[1], p[2]}) : 255;
                const uint8_t c[3] = {uint8_t(tint[0] * gray / 255), uint8_t(tint[1] * gray / 255), uint8_t(tint[2] * gray / 255)};
                over(out.at(x, y), c, p[3]);
            }
    }
    return out;
}

bool wireFromPicture(const ArtPicture& picture, WireKind kind, int scale, int cellW, int cellH, int cells, bool shades, bool outlines, WireStrip& out, std::string& error) {
    Box b;
    bool clear = false;
    for (int y = 0; y < picture.height; ++y)
        for (int x = 0; x < picture.width; ++x)
            if (picture.at(x, y)[3] >= 16) b.add(x, y);
            else clear = true;
    if (b.empty()) return error = "the picture is empty", false;
    if (!clear) return error = "the picture has no transparent pixels", false;
    ArtPicture cut = ArtPicture::blank(b.x1 - b.x0, b.y1 - b.y0);
    for (int y = 0; y < cut.height; ++y) std::copy_n(picture.at(b.x0, b.y0 + y), size_t(cut.width) * 4, cut.at(0, y));
    // In the cell with room for the outlines.
    const int margin = 2 * scale;
    const double k = std::min(double(cellW - 2 * margin) / cut.width, double(cellH - 2 * margin) / cut.height);
    const int w = std::max(1, int(std::lround(cut.width * k))), h = std::max(1, int(std::lround(cut.height * k)));
    const ArtPicture fit = resizedPicture(cut, w, h);
    const int left = (cellW - w) / 2, top = (cellH - h) / 2;
    // The brightness of each pixel, the brightest one white.
    std::vector<int> light(size_t(w) * size_t(h));
    int most = 1, least = 255;
    double mass = 0;
    std::vector<double> columns(static_cast<size_t>(w));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const uint8_t* c = fit.at(x, y);
            const int l = (c[0] * 77 + c[1] * 151 + c[2] * 28) >> 8;
            light[size_t(y) * size_t(w) + size_t(x)] = l;
            if (c[3] >= kThere) most = std::max(most, l), least = std::min(least, l);
            columns[size_t(x)] += c[3], mass += c[3];
        }
    if (most - least < 24) shades = false;  // (one shade: four places)
    // Four places with as much of the drawing each: left and right halves, and in each of them the upper and the lower half.
    int middle = 0;
    for (double sum = 0; middle < w && (sum += columns[size_t(middle)]) * 2 < mass;) ++middle;
    int half[2] = {h / 2, h / 2};
    for (int side = 0; side < 2; ++side) {
        double all = 0, sum = 0;
        const int x0 = side ? middle : 0, x1 = side ? w : middle;
        const auto row = [&](int y) {
            double r = 0;
            for (int x = x0; x < x1; ++x) r += fit.at(x, y)[3];
            return r;
        };
        for (int y = 0; y < h; ++y) all += row(y);
        for (half[side] = 0; half[side] < h && (sum += row(half[side])) * 2 < all;) ++half[side];
    }
    out = {};
    out.cellW = cellW, out.cellH = cellH, out.shades = shades, out.fine = kind == WireKind::Single && scale != 1;
    out.picture = ArtPicture::blank(cellW * cells, cellH);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const uint8_t* c = fit.at(x, y);
            if (!c[3]) continue;
            const int l = light[size_t(y) * size_t(w) + size_t(x)], side = x >= middle;
            const int cell = shades ? std::clamp((most - l) * kParts / (most - least + 1), 0, kParts - 1) : side + (y >= half[side] ? 2 : 0);
            uint8_t* o = out.picture.at(cell * cellW + left + x, top + y);
            o[0] = o[1] = o[2] = uint8_t(shades ? 255 : std::clamp(l * 255 / most, 0, 255)), o[3] = c[3];
        }
    const ArtPicture shape = silhouette(out);
    if (kind != WireKind::Single) {
        keepLines(out);
        for (size_t i = 0; i < out.picture.rgba.size(); i += 4)
            if (out.picture.rgba[i + 3]) std::fill_n(&out.picture.rgba[i], 3, uint8_t(255));
    }
    if (outlines) drawOutlines(out, ringOf(kind, scale), shape);
    drawWhole(out);
    return true;
}

// --- The classic files ---------------------------------------------------------------------------------------------------------

bool setGrpFrame(Bytes& file, int frame, int width, int height, const std::vector<uint8_t>& pixels, std::string& error) {
    Grp g;
    if (!g.parse(file) || g.frames.empty()) return error = "it is not a .grp file", false;
    const int count = int(g.frames.size());
    if (frame < 0 || frame > count || frame >= 0xFFFF || width > g.width || height > g.height || width > 255 || height > 255 || pixels.size() < size_t(width) * size_t(height))
        return error = "the picture does not fit", false;
    Box b;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            if (pixels[size_t(y) * size_t(width) + size_t(x)]) b.add(x, y);
    if (b.empty()) b = {0, 0, 1, 1};
    const auto put32 = [&](size_t at, uint32_t v) {
        for (size_t k = 0; k < 4; ++k) file[at + k] = uint8_t(v >> (8 * k));
    };
    const size_t at = 6 + size_t(frame) * 8;
    if (frame == count) {
        file.insert(file.begin() + std::ptrdiff_t(at), 8, uint8_t(0));
        for (int f = 0; f < count; ++f) put32(6 + size_t(f) * 8 + 4, readU32(file, 6 + size_t(f) * 8 + 4) + 8);
        file[0] = uint8_t(count + 1), file[1] = uint8_t((count + 1) >> 8);
    } else {  // its old rows go when they are the file's last and only its own (so a frame that changes often does not make the file grow)
        const uint32_t own = readU32(file, at + 4);
        bool last = own >= 6 + size_t(count) * 8;
        for (int f = 0; f < count && last; ++f) last = f == frame || readU32(file, 6 + size_t(f) * 8 + 4) < own;
        if (last) {  // (no row of another frame reaches into them)
            size_t end = 0;
            for (int f = 0; f < count; ++f) {
                if (f == frame) continue;
                const size_t base = readU32(file, 6 + size_t(f) * 8 + 4);
                for (int row = 0; row < g.frames[size_t(f)].height; ++row) end = std::max(end, base + readU16(file, base + size_t(row) * 2) + 1);
            }
            if (end <= own) file.resize(own);
        }
    }
    const int w = b.x1 - b.x0, h = b.y1 - b.y0;
    std::vector<Bytes> rows(static_cast<size_t>(h));
    for (int y = 0; y < h; ++y) {
        const uint8_t* p = &pixels[size_t(b.y0 + y) * size_t(width) + size_t(b.x0)];
        Bytes& r = rows[size_t(y)];
        for (int x = 0; x < w;) {
            int n = 1;
            while (x + n < w && p[x + n] == p[x] && n < (p[x] ? 63 : 127)) ++n;
            if (!p[x]) r.push_back(uint8_t(0x80 | n));
            else if (n > 2) r.push_back(uint8_t(0x40 | n)), r.push_back(p[x]);
            else {  // the pixels up to the next empty one or a run
                n = 0;
                while (x + n < w && n < 63 && p[x + n] && !(x + n + 2 < w && p[x + n] == p[x + n + 1] && p[x + n] == p[x + n + 2])) ++n;
                r.push_back(uint8_t(n)), r.insert(r.end(), p + x, p + x + n);
            }
            x += n;
        }
    }
    const size_t base = file.size();
    size_t offset = size_t(h) * 2;
    for (const Bytes& r : rows) appendU16(file, uint16_t(offset)), offset += r.size();
    for (const Bytes& r : rows) file.insert(file.end(), r.begin(), r.end());
    file[at] = uint8_t(b.x0), file[at + 1] = uint8_t(b.y0), file[at + 2] = uint8_t(w), file[at + 3] = uint8_t(h);
    put32(at + 4, uint32_t(base));
    return true;
}

// The pixels of a frame of a file like it.
static bool setGrpPixels(Bytes& file, int frame, const Grp::Frame& f, std::string& error) {
    const int w = f.x + f.width, h = f.y + f.height;
    std::vector<uint8_t> px(size_t(w) * size_t(h));
    for (int y = 0; y < f.height; ++y)
        if (f.width) std::copy_n(&f.pixels[size_t(y) * f.width], f.width, &px[size_t(f.y + y) * size_t(w) + f.x]);
    return setGrpFrame(file, frame, w, h, px, error);
}

// --- The mod's files -----------------------------------------------------------------------------------------------------------

fs::path ModWires::file(WireKind kind, int scale) const {
    const std::string n = std::string(name(kind)) + (scale ? ".dds.grp" : ".grp");
    if (scale == 4 || scale == 0) return findPath(folder_, {"unit", "wirefram", n});
    return findPath(folder_, {scale == 2 ? "HD2" : "SD", "unit", "wirefram", n});
}
bool ModWires::there(WireKind kind, int scale) const {
    std::error_code ec;
    return fs::exists(file(kind, scale), ec);
}

bool ModWires::read(WireKind kind, int scale, DdsGrp& out, ModArt::From& from, std::string& error) const {
    std::error_code ec;
    const fs::path own = file(kind, scale);
    Bytes b;
    from = fs::exists(own, ec) ? ModArt::From::Mod : ModArt::From::Game;
    if (from == ModArt::From::Mod) return (readDisk(own, b, error) && out.read(b, error)) || (error = utf8(own) + ": " + error, false);
    return game_.readFileOffThread(gamePath(kind, scale), b, error) && out.read(b, error);
}

// The frame in SD, from the mod's file or the game's: the cell, the place in it and whether the parts are shades.
bool ModWires::sdStrip(WireKind kind, int frame, const DdsGrp* sd, WireStrip& out) const {
    DdsGrp g;
    ModArt::From from;
    std::string error;
    ArtPicture p;
    if (!sd && !read(kind, 1, g, from, error)) return false;
    if (!filePicture(sd ? *sd : g, frame, p, error) || p.width < kSmallCells || p.width % kSmallCells) return false;
    out = wireStrip(kind, 1, p, nullptr);
    // Shades or places: the classic file's colors tell it, the mod's or the game's.
    Bytes b;
    Grp classic;
    if ((there(kind, 0) ? readDisk(file(kind, 0), b, error) : game_.readFileOffThread(gamePath(kind, 0), b, error)) && classic.parse(b) && frame < int(classic.frames.size()))
        for (const uint8_t v : classic.frames[size_t(frame)].pixels)
            if (v >= kPlaceIndex[0] && v <= kShadeIndex[kParts - 1]) {
                out.shades = v >= kShadeIndex[0];
                break;
            }
    return true;
}

bool ModWires::frame(WireKind kind, int scale, int frame, WireStrip& out, ModArt::From& from, std::string& error) const {
    out = {}, from = ModArt::From::None, error.clear();
    DdsGrp g;
    ArtPicture p;
    if (!read(kind, scale, g, from, error) || !filePicture(g, frame, p, error)) return from = ModArt::From::None, false;
    WireStrip sd;
    const bool have = sdStrip(kind, frame, scale == 1 ? &g : nullptr, sd);
    if (scale == 1 && !have) return error = "wireframe " + std::to_string(frame) + " has a picture of an unknown kind", from = ModArt::From::None, false;
    out = scale == 1 ? std::move(sd) : wireStrip(kind, scale, p, have ? &sd : nullptr);
    if (kind == WireKind::Single && scale != 1 && out.cells() < kSmallCells) return error = "wireframe " + std::to_string(frame) + " has a picture of an unknown kind", out = {}, from = ModArt::From::None, false;
    if (from == ModArt::From::Mod) {
        Bytes b;
        DdsGrp game;
        std::string none;
        if (game_.readFileOffThread(gamePath(kind, scale), b, none) && game.read(b, none) && frame < int(game.frames.size()) && game.frames[size_t(frame)].dds == g.frames[size_t(frame)].dds) from = ModArt::From::Game;
    }
    return true;
}

bool ModWires::survey(WireKind kind, int& count, std::set<int>& changed, std::string& error) const {
    count = 0, changed.clear();
    bool ok = true, compared = false;
    for (const int scale : {1, 2, 4}) {
        if (!there(kind, scale)) continue;
        // (HD is four times HD2, and a change of HD changes HD2 too: its pictures are compared only when it is the one file)
        if (scale == 4 && compared) {
            std::ifstream in(file(kind, scale), std::ios::binary);
            char head[6] = {};
            if (in.read(head, 6)) count = std::max(count, int(uint8_t(head[4])) | int(uint8_t(head[5])) << 8);
            continue;
        }
        DdsGrp mod, game;
        ModArt::From from;
        Bytes b;
        if (!read(kind, scale, mod, from, error)) {
            ok = false;
            continue;
        }
        std::string none;
        if (!game_.readFileOffThread(gamePath(kind, scale), b, none) || !game.read(b, none)) game = {};
        for (size_t i = 0; i < mod.frames.size(); ++i)
            if (!changed.count(int(i)) && (i >= game.frames.size() || !looksSame(mod, game, int(i)))) changed.insert(int(i));
        count = std::max({count, int(mod.frames.size()), int(game.frames.size())}), compared = true;
    }
    if (!compared) {
        Bytes b;
        DdsGrp game;
        std::string none;
        if (game_.readFileOffThread(gamePath(kind, 1), b, ok ? error : none) && game.read(b, ok ? error : none)) count = std::max(count, int(game.frames.size()));
        else ok = false;
    }
    return ok;
}

bool ModWires::keepOld(WireKind kind, int frame, int scale, const WireStrip& strip, std::string& error) const {
    const fs::path folder = folder_ / ".stardraft" / "old";
    std::error_code ec;
    fs::create_directories(folder, ec);
    fs::path to;
    for (int n = 1; n == 1 || fs::exists(to, ec); ++n) to = folder / (std::string(name(kind)) + "_" + std::to_string(frame) + "." + scaleName(scale) + "." + std::to_string(n) + ".png");
    return writePngFile(to, strip.picture.width, strip.picture.height, strip.picture.rgba) || (error = "cannot write " + utf8(to), false);
}

bool ModWires::set(WireKind kind, int frame, const ArtPicture& picture, int like, std::vector<int>& scales, std::string& error) const {
    scales.clear(), error.clear();
    if (picture.empty()) return error = "the picture is empty", false;
    struct Size {
        int scale;
        bool there = false, fresh = false;  // the file has the frame, or gets it as its next one
        DdsGrp grp;
        ModArt::From from;
        WireStrip now;  // what it has (a new frame: what the one that it is like has)
    };
    // (SD first: it tells the others the cell)
    Size sizes[3] = {{1}, {2}, {4}};
    WireStrip sd;
    bool haveSd = false;
    for (Size& s : sizes) {
        if (!read(kind, s.scale, s.grp, s.from, error)) return false;
        const int count = int(s.grp.frames.size());
        s.there = frame >= 0 && frame < count, s.fresh = frame == count && like >= 0 && like < count;
        if (!s.there && !s.fresh) continue;
        ArtPicture p;
        const int of = s.there ? frame : like;
        if (!filePicture(s.grp, of, p, error)) return error = utf8(file(kind, s.scale)) + ": " + error, false;
        if (s.scale == 1) {
            if (!(haveSd = sdStrip(kind, of, &s.grp, sd))) return error = "wireframe " + std::to_string(of) + " has a picture of an unknown kind", false;
            s.now = sd;
        } else {
            if (!haveSd) haveSd = sdStrip(kind, of, nullptr, sd);
            s.now = wireStrip(kind, s.scale, p, haveSd ? &sd : nullptr);
            if (kind == WireKind::Single && (s.now.cells() < kSmallCells || p.width % p.height)) return error = "wireframe " + std::to_string(of) + " has a picture of an unknown kind", false;
        }
    }
    const Size *largest = nullptr, *source = nullptr;
    for (const Size& s : sizes)
        if (s.there || s.fresh) {
            largest = &s;
            if (s.now.picture.width == picture.width && s.now.picture.height == picture.height) source = &s;
        }
    if (!largest) return error = "the files have too few wireframes for number " + std::to_string(frame), false;

    WireStrip from;
    ArtPicture shape;
    std::array<bool, 8> take{};
    if (source) {
        from = source->now, from.picture = picture;
        for (int c = 0; c < std::min(8, from.cells()); ++c) take[size_t(c)] = source->fresh || !samePixels(from.cell(c), source->now.cell(c));
        if (std::none_of(take.begin(), take.end(), [](bool b) { return b; })) return true;
        if (!from.drawn(0) && !from.drawn(1) && !from.drawn(2) && !from.drawn(3)) return error = "the picture is empty", false;
        // The whole drawing follows the parts, but for a change of its own.
        if (kind == WireKind::Single && from.cells() > kWhole && !take[kWhole] && std::any_of(take.begin(), take.begin() + kSmallCells, [](bool b) { return b; })) drawWhole(from), take[kWhole] = true;
    } else {
        const WireStrip& n = largest->now;
        const int up = 4 / largest->scale;
        if (!wireFromPicture(picture, kind, 4, n.cellW * up, n.cellH * up, kind == WireKind::Single ? 8 : kSmallCells, n.shades, true, from, error)) return false;
        shape = silhouette(from);
        std::fill(take.begin(), take.begin() + kWhole + 1, true);
    }

    std::vector<std::pair<fs::path, Bytes>> files;
    WireStrip small;  // SD's new one, for the classic file
    for (Size& s : sizes) {
        if ((!s.there && !s.fresh) || (source && source != largest && source != &s)) continue;
        const bool flat = s.scale == 1 || kind != WireKind::Single;
        WireStrip next = s.now;
        if (source == &s) next.picture = from.picture;
        else if (source) {
            std::array<bool, 8> cells = take;
            // (outlines that this size does not have)
            if (!s.now.outlined()) cells[kOutside] = cells[kInside] = false;
            WireStrip lines = from;
            if (flat) keepLines(lines);
            scaleCells(lines, next, cells, s.scale == 1);
        } else {
            WireStrip lines = from;
            if (flat) keepLines(lines);
            std::array<bool, 8> parts{true, true, true, true};
            for (int c = kOutside; c <= std::min(kInside, next.cells() - 1); ++c) putCell(next, c, ArtPicture::blank(next.cellW, next.cellH));
            scaleCells(lines, next, parts, s.scale == 1);
            // Outlines where the wireframe had them; one with a single part ("Blank") tells nothing.
            if (s.now.outlined() || s.now.drawn(0) + s.now.drawn(1) + s.now.drawn(2) + s.now.drawn(3) < 2) drawOutlines(next, ringOf(kind, s.scale), shape);
            drawWhole(next);
        }
        if (s.scale == 1) small = next;
        const ArtPicture p = wireFilePicture(kind, s.scale, next);
        if (p.empty()) return error = "the picture is empty", false;
        if (s.there && s.from == ModArt::From::Mod) {
            Bytes b;
            DdsGrp game;
            std::string none;
            const bool its = game_.readFileOffThread(gamePath(kind, s.scale), b, none) && game.read(b, none) && frame < int(game.frames.size()) && game.frames[size_t(frame)].dds == s.grp.frames[size_t(frame)].dds;
            if (!its && !keepOld(kind, frame, s.scale, s.now, error)) return false;
        }
        setFrame(s.grp, frame, p);
        files.emplace_back(file(kind, s.scale), s.grp.write());
        s.grp = {};
        scales.insert(scales.begin(), s.scale);
    }
    if (small.cellW && there(kind, 0)) {
        const fs::path classic = file(kind, 0);
        Bytes b;
        Grp g;
        if (!readDisk(classic, b, error)) return false;
        if (!g.parse(b) || g.frames.empty()) return error = utf8(classic) + ": it is not a .grp file", false;
        if (frame <= int(g.frames.size())) {  // (a file with fewer frames: the mod does without this one)
            std::vector<uint8_t> px(size_t(small.cellW) * size_t(small.cellH));
            for (int c = 0; c < std::min(kSmallCells, small.cells()); ++c)
                for (int y = 0; y < small.cellH; ++y)
                    for (int x = 0; x < small.cellW; ++x)
                        if (small.picture.at(c * small.cellW + x, y)[3] >= kThere) px[size_t(y) * size_t(small.cellW) + size_t(x)] = small.shades && c < kParts ? kShadeIndex[c] : kPlaceIndex[c];
            if (!setGrpFrame(b, frame, small.cellW, small.cellH, px, error)) return error = utf8(classic) + ": " + error, false;
            files.emplace_back(classic, std::move(b));
        }
    }
    return writeAll(files, error) || (scales.clear(), false);
}

bool ModWires::copy(WireKind kind, int frame, int to, std::vector<int>& scales, std::string& error) const {
    std::vector<std::pair<fs::path, Bytes>> files;
    scales.clear(), error.clear();
    for (const int scale : {4, 2, 1}) {
        DdsGrp g;
        ModArt::From from;
        if (!read(kind, scale, g, from, error)) return false;
        if (int(g.frames.size()) != to || frame < 0 || frame >= to) continue;
        g.frames.push_back(DdsGrp::Frame(g.frames[size_t(frame)]));
        files.emplace_back(file(kind, scale), g.write());
        scales.push_back(scale);
    }
    if (files.empty()) return error = "the files have too few wireframes for number " + std::to_string(to), false;
    if (there(kind, 0)) {
        const fs::path classic = file(kind, 0);
        Bytes b;
        Grp g;
        if (!readDisk(classic, b, error)) return false;
        if (!g.parse(b) || g.frames.empty()) return error = utf8(classic) + ": it is not a .grp file", false;
        if (int(g.frames.size()) == to && frame < to) {
            if (!setGrpPixels(b, to, g.frames[size_t(frame)], error)) return error = utf8(classic) + ": " + error, false;
            files.emplace_back(classic, std::move(b));
        }
    }
    return writeAll(files, error) || (scales.clear(), false);
}

bool ModWires::reset(WireKind kind, int frame, std::string& error) const {
    std::vector<std::pair<fs::path, Bytes>> files;
    error.clear();
    for (const int scale : {1, 2, 4}) {
        if (!there(kind, scale)) continue;
        DdsGrp mod, game;
        ModArt::From from;
        Bytes b;
        if (!read(kind, scale, mod, from, error) || !game_.readFileOffThread(gamePath(kind, scale), b, error) || !game.read(b, error)) return false;
        if (frame < 0 || frame >= int(game.frames.size())) return error = "the game has no such wireframe", false;
        if (frame >= int(mod.frames.size())) continue;
        if (mod.frames[size_t(frame)].dds != game.frames[size_t(frame)].dds) {
            WireStrip was;
            std::string damaged;
            if (ArtPicture p; filePicture(mod, frame, p, damaged)) {  // (a picture that cannot be read has no copy)
                WireStrip sd;
                const bool have = sdStrip(kind, frame, scale == 1 ? &mod : nullptr, sd);
                if (!keepOld(kind, frame, scale, scale == 1 && have ? sd : wireStrip(kind, scale, p, have ? &sd : nullptr), error)) return false;
            }
        }
        mod.frames[size_t(frame)] = game.frames[size_t(frame)];
        Bytes now = mod.write();
        if (now == b) now.clear();
        files.emplace_back(file(kind, scale), std::move(now));
    }
    if (there(kind, 0)) {
        const fs::path classic = file(kind, 0);
        Bytes b, its;
        Grp mod, game;
        if (!readDisk(classic, b, error) || !game_.readFileOffThread(gamePath(kind, 0), its, error)) return false;
        if (!mod.parse(b) || !game.parse(its)) return error = utf8(classic) + ": it is not a .grp file", false;
        if (frame >= 0 && frame < int(mod.frames.size()) && frame < int(game.frames.size())) {
            if (!setGrpPixels(b, frame, game.frames[size_t(frame)], error)) return error = utf8(classic) + ": " + error, false;
            // The game's file again when all frames show what its frames do.
            Grp now;
            bool same = now.parse(b) && now.frames.size() == game.frames.size() && now.width == game.width && now.height == game.height;
            for (size_t i = 0; same && i < now.frames.size(); ++i) {
                const Grp::Frame &x = now.frames[i], &y = game.frames[i];
                same = x.x == y.x && x.y == y.y && x.width == y.width && x.height == y.height && x.pixels == y.pixels;
            }
            files.emplace_back(classic, same ? Bytes{} : std::move(b));
        }
    }
    return writeAll(files, error);
}

}  // namespace stardraft
