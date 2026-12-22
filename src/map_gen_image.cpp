// The map generator's maps from a picture (New map, Image): the picture's colors as terrains, or its tiles as they are.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <unordered_map>

#include "stardraft/isom_core.h"
#include "stardraft/media.h"
#include "map_gen_parts.h"

namespace stardraft {

namespace {
// The last image read (the preview reads it again at each change): its file, time and pixels.
struct ImageCache {
    std::mutex m;
    std::filesystem::path file;
    std::filesystem::file_time_type time{};
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;
};
ImageCache& imageCache() {
    static ImageCache c;
    return c;
}
bool readImage(const std::filesystem::path& file, int& w, int& h, std::vector<uint8_t>& rgba) {
    std::error_code ec;
    const std::filesystem::file_time_type t = std::filesystem::last_write_time(file, ec);
    if (ec) return false;
    ImageCache& c = imageCache();
    {
        std::lock_guard<std::mutex> lock(c.m);
        if (c.file == file && c.time == t && c.w > 0) return w = c.w, h = c.h, rgba = c.rgba, true;
    }
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (!decodePicture(bytes, w, h, rgba) || w <= 0 || h <= 0) return false;
    std::lock_guard<std::mutex> lock(c.m);
    c.file = file, c.time = t, c.w = w, c.h = h, c.rgba = rgba;
    return true;
}
}  // namespace

bool readImageFile(const std::filesystem::path& file, int& w, int& h, std::vector<uint8_t>& rgba) { return readImage(file, w, h, rgba); }

// The level that a colors' rule gives a color (MeleeSettings::imageColorRule).
static uint8_t colorRuleLevel(int rule, double r, double g, double b) {
    const double light = (0.299 * r + 0.587 * g + 0.114 * b) / 255.0, hi = std::max({r, g, b}), lo = std::min({r, g, b});
    const bool gray = hi - lo < 40;
    if (rule == 1) {  // Satellite: blue water, green ground, the rest (rock, sand, snow) high ground
        if (b > r + 16 && b >= g) return kGenWater;
        if (g >= r && g > b && !gray) return kGenLow;
        return light > 0.35 ? kGenHigh : kGenLow;
    }
    if (rule == 2) {  // Heat map: by the hue (cold: water; warm: high ground); a gray by its light
        if (gray) return light < 0.33 ? kGenWater : light > 0.66 ? kGenHigh : kGenLow;
        double hue = hi == r ? std::fmod((g - b) / (hi - lo), 6.0) : hi == g ? (b - r) / (hi - lo) + 2 : (r - g) / (hi - lo) + 4;
        hue *= 60;
        if (hue < 0) hue += 360;
        if (hue >= 170 && hue < 290) return kGenWater;   // (cyan, blue, violet)
        if (hue >= 70 && hue < 170) return kGenLow;      // (green)
        return kGenHigh;                                 // (yellow, orange, red, magenta)
    }
    if (rule == 3) {  // Red, green, blue: the strongest of the three
        if (gray) return kGenLow;
        return hi == b ? kGenWater : hi == r ? kGenHigh : kGenLow;
    }
    if (b > r + 24 && b >= g) return kGenWater;  // Map: blue; white, light gray
    if (light > 0.72 && hi - lo < 48) return kGenHigh;
    return kGenLow;
}

bool imageHasClear(const std::filesystem::path& file) {
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;
    if (file.empty() || !readImage(file, w, h, rgba)) return false;
    for (size_t i = 0; i < size_t(w) * size_t(h); ++i)
        if (rgba[i * 4 + 3] < 128) return true;
    return false;
}

// The image's three main color groups, dark to light (the Own colors rule): k-means from the dark, middle and light
// pixels of at most 64 x 64 samples (transparent pixels are left out). False: the image has no pixel that shows.
static bool imageGroups(int iw, int ih, const std::vector<uint8_t>& rgba, double c[3][3]) {
    std::vector<std::array<double, 3>> px;
    const int stepX = std::max(1, iw / 64), stepY = std::max(1, ih / 64);
    for (int y = stepY / 2; y < ih; y += stepY)
        for (int x = stepX / 2; x < iw; x += stepX) {
            const uint8_t* q = &rgba[(size_t(y) * size_t(iw) + size_t(x)) * 4];
            if (q[3] >= 128) px.push_back({double(q[0]), double(q[1]), double(q[2])});
        }
    if (px.empty()) return false;
    auto light = [](const std::array<double, 3>& p) { return 0.299 * p[0] + 0.587 * p[1] + 0.114 * p[2]; };
    std::sort(px.begin(), px.end(), [&](const auto& a, const auto& b) { return light(a) < light(b); });
    for (int k = 0; k < 3; ++k) {
        const auto& p = px[std::min(px.size() - 1, px.size() * size_t(1 + 2 * k) / 6)];
        c[k][0] = p[0], c[k][1] = p[1], c[k][2] = p[2];
    }
    for (int it = 0; it < 12; ++it) {
        double sum[3][3] = {}, n[3] = {};
        for (const auto& p : px) {
            int best = 0;
            double bd = 1e30;
            for (int k = 0; k < 3; ++k) {
                const double d = (p[0] - c[k][0]) * (p[0] - c[k][0]) + (p[1] - c[k][1]) * (p[1] - c[k][1]) + (p[2] - c[k][2]) * (p[2] - c[k][2]);
                if (d < bd) bd = d, best = k;
            }
            sum[best][0] += p[0], sum[best][1] += p[1], sum[best][2] += p[2], ++n[best];
        }
        for (int k = 0; k < 3; ++k)
            if (n[k] > 0) c[k][0] = sum[k][0] / n[k], c[k][1] = sum[k][1] / n[k], c[k][2] = sum[k][2] / n[k];
    }
    // (dark to light)
    auto lightOf = [&](int k) { return 0.299 * c[k][0] + 0.587 * c[k][1] + 0.114 * c[k][2]; };
    for (int a = 0; a < 3; ++a)
        for (int b = a + 1; b < 3; ++b)
            if (lightOf(b) < lightOf(a)) std::swap(c[a][0], c[b][0]), std::swap(c[a][1], c[b][1]), std::swap(c[a][2], c[b][2]);
    return true;
}

// The image's average color in a rectangle of it (transparent pixels: middle gray).
static void imageAverage(int iw, int ih, const std::vector<uint8_t>& rgba, double x0d, double y0d, double x1d, double y1d, double out[3]) {
    const int x0 = std::clamp(int(x0d), 0, iw - 1), x1 = std::clamp(int(std::ceil(x1d)), x0 + 1, iw);
    const int y0 = std::clamp(int(y0d), 0, ih - 1), y1 = std::clamp(int(std::ceil(y1d)), y0 + 1, ih);
    double r = 0, g = 0, b = 0, n = 0;
    for (int py = y0; py < y1; ++py)
        for (int px = x0; px < x1; ++px) {
            const uint8_t* q = &rgba[(size_t(py) * size_t(iw) + size_t(px)) * 4];
            const double a = q[3] / 255.0;
            r += q[0] * a + 128 * (1 - a), g += q[1] * a + 128 * (1 - a), b += q[2] * a + 128 * (1 - a), ++n;
        }
    out[0] = r / n, out[1] = g / n, out[2] = b / n;
}

// The level of each point of the tile grid ((size + 1) x (size + 1)) from an image: each point is the average of the
// image's pixels round it (transparent pixels count as ground).
static std::vector<uint8_t> imageLevels(const MeleeSettings& s, int size, int sizeH, int iw, int ih, const std::vector<uint8_t>& rgba) {
    std::vector<uint8_t> levels(size_t(size + 1) * size_t(sizeH + 1), kGenLow);
    double ox = 0, oy = 0, sw = iw, sh = ih;  // (the part of the image used: all, or the middle square)
    if (s.imageCrop) {
        sw = std::min(double(iw), double(ih) * size / sizeH), sh = sw * sizeH / size;  // (the middle part with the map's proportions)
        ox = (iw - sw) / 2, oy = (ih - sh) / 2;
    }
    // Own colors: the three color groups (dark, middle, light) and the level of each, in one of the 6 orders.
    static const uint8_t kOrders[6][3] = {{kGenWater, kGenLow, kGenHigh}, {kGenLow, kGenWater, kGenHigh}, {kGenLow, kGenHigh, kGenWater},
                                          {kGenHigh, kGenLow, kGenWater}, {kGenHigh, kGenWater, kGenLow}, {kGenWater, kGenHigh, kGenLow}};
    double groups[3][3];
    const bool own = s.imageColors && s.imageColorRule == 4 && imageGroups(iw, ih, rgba, groups);
    const uint8_t* order = kOrders[std::clamp(s.imageColorOrder, 0, 5)];
    for (int y = 0; y <= sizeH; ++y)
        for (int x = 0; x <= size; ++x) {
            const double cx = ox + sw * x / size, cy = oy + sh * y / sizeH, rx = std::max(0.5, sw / size / 2), ry = std::max(0.5, sh / sizeH / 2);
            double avg[3];
            imageAverage(iw, ih, rgba, cx - rx, cy - ry, cx + rx, cy + ry, avg);  // (transparent: middle gray, ground)
            const double r = avg[0], g = avg[1], b = avg[2];
            const double light = (0.299 * r + 0.587 * g + 0.114 * b) / 255.0;
            uint8_t level = kGenLow;
            if (own) {
                int best = 0;
                double bd = 1e30;
                for (int k = 0; k < 3; ++k) {
                    const double d = (r - groups[k][0]) * (r - groups[k][0]) + (g - groups[k][1]) * (g - groups[k][1]) + (b - groups[k][2]) * (b - groups[k][2]);
                    if (d < bd) bd = d, best = k;
                }
                level = order[best];
            } else if (s.imageColors) {
                level = colorRuleLevel(s.imageColorRule, r, g, b);
            } else {
                // (the contrast: the light and the dark parts further from the middle, or nearer)
                const double k = std::pow(2.0, (std::clamp(s.imageContrast, 0, 100) - 50) / 25.0);
                const double lit = std::clamp(0.5 + (light - 0.5) * k, 0.0, 1.0);
                const int v = int(std::lround((s.imageInvert ? 1 - lit : lit) * 100));
                level = v < s.imageWater ? kGenWater : v > s.imageHigh ? kGenHigh : kGenLow;
            }
            levels[size_t(y) * size_t(size + 1) + size_t(x)] = level;
        }
    return levels;
}

// The map tiles that are null (1), `size` x `size`: the image's transparent parts (MeleeSettings::imageNullClear).
// Empty: none.
static std::vector<uint8_t> imageNulls(const MeleeSettings& s, int size, int sizeH, int iw, int ih, const std::vector<uint8_t>& rgba) {
    if (!s.imageNullClear) return {};
    std::vector<uint8_t> out(size_t(size) * size_t(sizeH), 0);
    double ox = 0, oy = 0, sw = iw, sh = ih;
    if (s.imageCrop) {
        sw = std::min(double(iw), double(ih) * size / sizeH), sh = sw * sizeH / size;  // (the middle part with the map's proportions)
        ox = (iw - sw) / 2, oy = (ih - sh) / 2;
    }
    bool any = false;
    for (int y = 0; y < sizeH; ++y)
        for (int x = 0; x < size; ++x) {
            const double x0 = ox + sw * x / size, y0 = oy + sh * y / sizeH, x1 = ox + sw * (x + 1) / size, y1 = oy + sh * (y + 1) / sizeH;
            // (the middle pixel's alpha)
            const int px = std::clamp(int((x0 + x1) / 2), 0, iw - 1), py = std::clamp(int((y0 + y1) / 2), 0, ih - 1);
            const bool null = rgba[(size_t(py) * size_t(iw) + size_t(px)) * 4 + 3] < 128;
            out[size_t(y) * size_t(size) + size_t(x)] = null, any |= null;
        }
    return any ? out : std::vector<uint8_t>{};
}

// What a tile is matched by: the colors of its 4 quarters (12 values), or their light and saturation (0 to 255 each,
// the hue left out: 8 values and 4 zeros).
static void tileFeature(const double q[4][3], bool light, float f[12]) {
    for (int k = 0; k < 4; ++k) {
        const double r = q[k][0], g = q[k][1], b = q[k][2];
        if (!light) {
            f[k * 3] = float(r), f[k * 3 + 1] = float(g), f[k * 3 + 2] = float(b);
            continue;
        }
        const double hi = std::max({r, g, b}), lo = std::min({r, g, b}), l = (hi + lo) / 2;
        const double sat = hi == lo ? 0 : (hi - lo) / (255 - std::fabs(hi + lo - 255)) * 255;
        f[k * 3] = float(l), f[k * 3 + 1] = float(sat * 0.6), f[k * 3 + 2] = 0;  // (saturation counts less than the light)
    }
}

// The image's color after the Tiles adjustments (TER-107): brightness, contrast, saturation, then the hue's turn round
// the gray axis.
static void imageAdjust(const MeleeSettings& s, double c[3]) {
    if (s.imageHue == 0 && s.imageSaturation == 100 && s.imageBrightness == 0 && s.imageContrast == 50) return;
    const double add = std::clamp(s.imageBrightness, -50, 50) * 2.55, k = std::pow(2.0, (std::clamp(s.imageContrast, 0, 100) - 50) / 25.0);
    for (int i = 0; i < 3; ++i) c[i] = 128 + (c[i] + add - 128) * k;
    const double sat = std::clamp(s.imageSaturation, 0, 200) / 100.0, gray = 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2];
    for (int i = 0; i < 3; ++i) c[i] = gray + (c[i] - gray) * sat;
    if (s.imageHue != 0) {
        const double a = s.imageHue * 3.14159265358979323846 / 180, cs = std::cos(a), sn = std::sin(a);
        const double r = c[0], g = c[1], b = c[2];
        c[0] = r * (0.213 + cs * 0.787 - sn * 0.213) + g * (0.715 - cs * 0.715 - sn * 0.715) + b * (0.072 - cs * 0.072 + sn * 0.928);
        c[1] = r * (0.213 - cs * 0.213 + sn * 0.143) + g * (0.715 + cs * 0.285 + sn * 0.140) + b * (0.072 - cs * 0.072 - sn * 0.283);
        c[2] = r * (0.213 - cs * 0.213 - sn * 0.787) + g * (0.715 - cs * 0.715 + sn * 0.715) + b * (0.072 + cs * 0.928 + sn * 0.072);
    }
    for (int i = 0; i < 3; ++i) c[i] = std::clamp(c[i], 0.0, 255.0);
}

// Image as tiles: each map tile is the tileset's tile with the nearest 4 quarters (TER-107). The tiles: the terrain
// groups (not the doodads' groups, from 1024), each megatile once.
static std::vector<uint16_t> imageTiles(const Tileset& ts, const MeleeSettings& s, int size, int sizeH, int iw, int ih, const std::vector<uint8_t>& rgba) {
    struct Cand {
        float f[12];
        float sum;
        uint16_t tile;
    };
    std::vector<Cand> cands;
    std::set<uint32_t> seen;
    for (size_t gi = 2; gi < std::min<size_t>(ts.groups.size(), 1024); ++gi)
        for (int i = 0; i < 16; ++i) {
            const uint16_t mt = ts.groups[gi].megatiles[size_t(i)];
            if (!mt || mt >= ts.megatiles.size() || !seen.insert(mt).second) continue;
            double q[4][3] = {};
            int n[4] = {};
            for (int m = 0; m < 16; ++m) {
                const uint32_t mini = ts.megatiles[mt][size_t(m)] >> 1;
                if (mini >= ts.minitiles.size()) continue;
                const int k = (m / 4 >= 2) * 2 + (m % 4 >= 2);
                for (uint8_t px : ts.minitiles[mini]) {
                    const Rgb& c = ts.palette[px];
                    q[k][0] += c.r, q[k][1] += c.g, q[k][2] += c.b, ++n[k];
                }
            }
            for (int k = 0; k < 4; ++k)
                for (int c = 0; c < 3; ++c) q[k][c] /= std::max(1, n[k]);
            Cand cd{};
            tileFeature(q, s.imageMatchLight, cd.f);
            for (float v : cd.f) cd.sum += v;
            cd.tile = uint16_t(gi * 16 + size_t(i));
            cands.push_back(cd);
        }
    std::vector<uint16_t> tiles(size_t(size) * size_t(sizeH), 0);
    if (cands.empty()) return tiles;
    // (sorted by the sum of the values: |a - b|^2 >= (sum a - sum b)^2 / 12, so the search goes out from the nearest sum
    // and stops where that bound is more than the best found)
    std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.sum < b.sum; });
    double ox = 0, oy = 0, sw = iw, sh = ih;
    if (s.imageCrop) {
        sw = std::min(double(iw), double(ih) * size / sizeH), sh = sw * sizeH / size;  // (the middle part with the map's proportions)
        ox = (iw - sw) / 2, oy = (ih - sh) / 2;
    }
    const double tw = sw / size, th = sh / sizeH;
    std::unordered_map<std::string, uint16_t> memo;  // (the same quarters, each value to a whole number: the same tile)
    for (int y = 0; y < sizeH; ++y)
        for (int x = 0; x < size; ++x) {
            double q[4][3];
            for (int k = 0; k < 4; ++k) {
                const double qx = ox + (x + (k % 2) * 0.5) * tw, qy = oy + (y + (k / 2) * 0.5) * th;
                imageAverage(iw, ih, rgba, qx, qy, qx + tw / 2, qy + th / 2, q[k]);
                imageAdjust(s, q[k]);
            }
            float f[12];
            tileFeature(q, s.imageMatchLight, f);
            std::string key(12, '\0');
            for (int k = 0; k < 12; ++k) key[size_t(k)] = char(std::clamp(int(std::lround(f[k])), 0, 255));
            if (auto m = memo.find(key); m != memo.end()) {
                tiles[size_t(y) * size_t(size) + size_t(x)] = m->second;
                continue;
            }
            float sum = 0;
            for (float v : f) sum += v;
            auto dist = [&](const Cand& c) {
                float d = 0;
                for (int k = 0; k < 12; ++k) d += (c.f[k] - f[k]) * (c.f[k] - f[k]);
                return d;
            };
            const size_t mid = size_t(std::lower_bound(cands.begin(), cands.end(), sum, [](const Cand& c, float v) { return c.sum < v; }) - cands.begin());
            float best = std::numeric_limits<float>::max();
            uint16_t pick = cands[std::min(mid, cands.size() - 1)].tile;
            for (size_t up = mid, down = mid; up < cands.size() || down > 0;) {
                bool any = false;
                if (up < cands.size()) {
                    const float gap = cands[up].sum - sum;
                    if (gap * gap / 12 < best) {
                        if (const float d = dist(cands[up]); d < best) best = d, pick = cands[up].tile;
                        ++up, any = true;
                    } else up = cands.size();
                }
                if (down > 0) {
                    const float gap = sum - cands[down - 1].sum;
                    if (gap * gap / 12 < best) {
                        if (const float d = dist(cands[down - 1]); d < best) best = d, pick = cands[down - 1].tile;
                        --down, any = true;
                    } else down = 0;
                }
                if (!any) break;
            }
            memo[key] = pick;
            tiles[size_t(y) * size_t(size) + size_t(x)] = pick;
        }
    return tiles;
}

// Image: the water, the ground and the high ground where the image has them; the patch terrains by their shares.
bool generateImage(Editor& ed, const MeleeSettings& s, uint32_t seed, MeleeResult& result, std::string& error, bool preview) {
    const auto t0 = std::chrono::steady_clock::now();
    const int size = std::clamp(s.size / 4 * 4, 64, 256);
    const int sizeH = mapHeight(s);
    int iw = 0, ih = 0;
    std::vector<uint8_t> rgba;
    if (s.image.empty() || !readImage(s.image, iw, ih, rgba)) {  // (the preview: a blank map and the page's warning; Create: an error)
        result.problem = s.image.empty() ? "no image" : "unreadable image";
        if (!preview) return error = s.image.empty() ? "Choose an image" : "Could not read the image (PNG, BMP, GIF or JPEG)", false;
        return ed.newMap(uint16_t(size), uint16_t(sizeH), s.era, 1, error);
    }
    if (s.imageTiles) {  // (raw tiles: no ISOM, no doodads)
        if (!ed.newMap(uint16_t(size), uint16_t(sizeH), s.era, 1, error)) return false;
        std::vector<uint16_t> tiles = imageTiles(ed.tileset(), s, size, sizeH, iw, ih, rgba);
        const std::vector<uint8_t> nulls = imageNulls(s, size, sizeH, iw, ih, rgba);
        for (size_t i = 0; i < nulls.size() && i < tiles.size(); ++i)
            if (nulls[i]) tiles[i] = 0;
        if (!ed.newMapFromTiles(uint16_t(size), uint16_t(sizeH), s.era, tiles, error)) return false;
        ed.finishGenerated({});
        result.ok = true;
        result.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return true;
    }
    TerrainGenParams p;
    p.width = uint16_t(size), p.height = uint16_t(sizeH), p.era = s.era, p.seed = seed ? seed : 1;
    p.shares = s.shares;
    patchShape(s, p);
    applyLayers(s, p);
    p.got = &result.layerGot;
    p.levels = imageLevels(s, size, sizeH, iw, ih, rgba);
    seedTileRandom(p.seed);
    if (!ed.generateMap(p, error)) return false;
    bool sea = false;  // (a tileset with no sea: the water points are low ground)
    for (const GenTerrain& g : generatorTerrains(s.era, ed.tileset())) sea |= g.role == GenTerrain::Sea;
    size_t wet = 0;
    for (uint8_t l : p.levels) wet += sea && l == kGenWater;
    result.water = float(wet) / float(p.levels.size());
    // (the null parts: null tiles in one edit, before the doodads)
    if (const std::vector<uint8_t> nulls = imageNulls(s, size, sizeH, iw, ih, rgba); !nulls.empty()) {
        std::vector<Editor::TileAt> cells;
        for (int y = 0; y < sizeH; ++y)
            for (int x = 0; x < size; ++x)
                if (nulls[size_t(y) * size_t(size) + size_t(x)]) cells.push_back({x, y, 0});
        ed.placeTileValues(cells);
    }
    terrainDoodads(ed, s, p.seed, {}, {}, preview);
    result.ok = true;
    result.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return true;
}

}  // namespace stardraft
