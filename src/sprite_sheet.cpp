#include "stardraft/sprite_sheet.h"
#include "stardraft/media.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace stardraft {

namespace {
constexpr int64_t kMostPixels = kMostPicturePixels;
bool seen(const ArtPicture& p, int x, int y) { return p.at(x, y)[3] != 0; }
std::string lowered(std::string s) {
    for (char& c : s) c = char(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    return s;
}
}  // namespace

bool SheetGrid::fit(int width, int height) {
    if (columns < 1 || rows < 1 || left < 0 || top < 0 || gapX < 0 || gapY < 0) return cellW = cellH = 0, false;
    const int64_t w = int64_t(width) - left - int64_t(columns - 1) * gapX, h = int64_t(height) - top - int64_t(rows - 1) * gapY;
    cellW = w > 0 ? int(w / columns) : 0, cellH = h > 0 ? int(h / rows) : 0;
    return cellW > 0 && cellH > 0;
}

bool SheetGrid::fill(int width, int height) {
    columns = rows = 1;
    if (cellW < 1 || cellH < 1 || left < 0 || top < 0 || gapX < 0 || gapY < 0) return false;
    columns = std::max(1, (width - left + gapX) / (cellW + gapX)), rows = std::max(1, (height - top + gapY) / (cellH + gapY));
    return inside(width, height);
}

int sheetColumns(int frames, int cellW, int cellH, bool turns) {
    if (turns && frames >= 17) return 17;
    const double wide = std::sqrt(double(std::max(1, frames)) * std::max(1, cellH) / std::max(1, cellW));
    return std::clamp(int(std::ceil(wide)), 1, std::max(1, frames));
}

bool makeSheet(const std::vector<ArtPicture>& cells, int columns, ArtPicture& out, SheetGrid& grid, std::string& error) {
    if (cells.empty() || columns < 1) return error = "there are no pictures", false;
    grid = {};
    grid.columns = columns, grid.rows = (int(cells.size()) + columns - 1) / columns;
    for (const ArtPicture& c : cells) grid.cellW = std::max(grid.cellW, c.width), grid.cellH = std::max(grid.cellH, c.height);
    if (!grid.cellW || !grid.cellH) return error = "there are no pictures", false;
    const int64_t w = int64_t(grid.columns) * grid.cellW, h = int64_t(grid.rows) * grid.cellH;
    if (w * h > kMostPixels || w > INT_MAX || h > INT_MAX) return error = "the sprite sheet is too large", false;
    out = ArtPicture::blank(int(w), int(h));
    for (int i = 0; i < int(cells.size()); ++i) {
        const ArtPicture& c = cells[size_t(i)];
        for (int y = 0; y < c.height; ++y) std::memcpy(out.at(grid.x(grid.column(i)), grid.y(grid.row(i)) + y), c.at(0, y), size_t(c.width) * 4);
    }
    return true;
}

bool artSheet(const AnimArt& art, const std::string& layer, bool turns, ArtPicture& out, SheetGrid& grid, std::string& error) {
    if (!art.layers.contains(layer) || art.frames <= 0) return error = "there are no pictures", false;
    // (cell by cell: all of them at once would take the memory twice)
    grid = {};
    grid.cellW = art.width, grid.cellH = art.height;
    grid.columns = sheetColumns(art.frames, art.width, art.height, turns), grid.rows = (art.frames + grid.columns - 1) / grid.columns;
    const int64_t w = int64_t(grid.columns) * grid.cellW, h = int64_t(grid.rows) * grid.cellH;
    if (w <= 0 || h <= 0) return error = "there are no pictures", false;
    if (w * h > kMostPixels) return error = "the sprite sheet is too large", false;
    out = ArtPicture::blank(int(w), int(h));
    for (int f = 0; f < art.frames; ++f) {
        const ArtPicture c = art.whole(layer, f);
        for (int y = 0; y < c.height; ++y) std::memcpy(out.at(grid.x(grid.column(f)), grid.y(grid.row(f)) + y), c.at(0, y), size_t(c.width) * 4);
    }
    return true;
}

std::vector<ArtPicture> sheetCells(const ArtPicture& sheet, const SheetGrid& g) {
    std::vector<ArtPicture> out;
    if (sheet.empty() || g.columns < 1 || g.rows < 1 || g.cellW < 1 || g.cellH < 1 || g.x(g.columns - 1) + g.cellW > sheet.width || g.y(g.rows - 1) + g.cellH > sheet.height) return out;
    // (what is there first: a sheet with a wrong grid can have a lot of empty cells)
    const auto empty = [&](int i) {
        const int x0 = g.x(g.column(i)), y0 = g.y(g.row(i));
        for (int y = 0; y < g.cellH; ++y)
            for (int x = 0; x < g.cellW; ++x)
                if (seen(sheet, x0 + x, y0 + y)) return false;
        return true;
    };
    int count = g.cells();
    while (count > 0 && empty(count - 1)) --count;
    for (int i = 0; i < count; ++i) {
        ArtPicture c = ArtPicture::blank(g.cellW, g.cellH);
        for (int y = 0; y < g.cellH; ++y) std::memcpy(c.at(0, y), sheet.at(g.x(g.column(i)), g.y(g.row(i)) + y), size_t(g.cellW) * 4);
        out.push_back(std::move(c));
    }
    return out;
}

SheetGrid guessGrid(const ArtPicture& sheet, const std::string& name, int frames, int cellW, int cellH) {
    SheetGrid g;
    const int w = sheet.width, h = sheet.height;
    // In the name: the last "17x13" (columns and rows) or "64x64" (the size of a cell) that fills the sheet.
    const std::string n = lowered(name);
    const auto digit = [&](size_t i) { return i < n.size() && n[i] >= '0' && n[i] <= '9'; };
    for (size_t at = n.size(); at-- > 1;) {
        if (n[at] != 'x' || !digit(at - 1) || !digit(at + 1)) continue;
        size_t from = at;
        while (from > 0 && digit(from - 1)) --from;
        if (at - from > 4) continue;
        const int columns = std::atoi(n.c_str() + from), rows = std::atoi(n.c_str() + at + 1);
        if (columns <= 0 || rows <= 0 || w % columns || h % rows) continue;
        const int64_t cells = int64_t(columns) * rows;
        const bool exact = frames > 0 && cells >= frames && cells - frames < columns;
        const bool size = !exact && ((columns == cellW && rows == cellH) || (columns == rows && columns >= 32) || w / columns < 8 || h / rows < 8);
        if (!size) return g.columns = columns, g.rows = rows, g.fit(w, h), g;
        if (columns >= 8 && rows >= 8) return g.cellW = columns, g.cellH = rows, g.fill(w, h), g;
    }
    // Cells of the image's own size, as many as it has frames.
    if (cellW > 0 && cellH > 0 && w % cellW == 0 && h % cellH == 0) {
        const int64_t columns = w / cellW, cells = columns * (h / cellH);
        if (frames > 0 && cells >= frames && cells - frames < columns) return g.columns = int(columns), g.rows = h / cellH, g.fit(w, h), g;
    }
    // The most columns and rows whose edges cut no picture and that all have one.
    std::vector<uint8_t> across(size_t(std::max(0, w))), down(size_t(std::max(0, h)));
    bool clear = false;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (seen(sheet, x, y)) across[size_t(x)] = down[size_t(y)] = 1;
            else clear = true;
    const auto parts = [&](const std::vector<uint8_t>& line) {
        const int size = int(line.size());
        for (int k = std::min(256, size / 8); k > 1; --k) {
            if (size % k) continue;
            const int cell = size / k;
            bool ok = true;
            for (int i = 0; i < k && ok; ++i) {
                if (i && line[size_t(i * cell - 1)] && line[size_t(i * cell)]) ok = false;
                else ok = std::find(line.begin() + i * cell, line.begin() + (i + 1) * cell, uint8_t(1)) != line.begin() + (i + 1) * cell;
            }
            if (ok) return k;
        }
        return 1;
    };
    if (!clear) return g.fit(w, h), g;
    // Or cells around pictures that are the same distance apart (a sheet with an edge or gaps).
    const auto spaced = [](const std::vector<uint8_t>& line, int& first, int& cell, int& gap) {
        std::vector<double> middles;
        for (size_t i = 0; i < line.size(); ++i) {
            if (!line[i]) continue;
            const size_t from = i;
            while (i < line.size() && line[i]) ++i;
            middles.push_back(double(from + i) / 2);
        }
        const int n = int(middles.size());
        if (n < 2) return 1;
        const double step = (middles.back() - middles.front()) / (n - 1);
        for (int i = 0; i < n; ++i)
            if (std::abs(middles[size_t(i)] - middles.front() - step * i) > step / 6) return 1;
        const int whole = int(std::lround(step));
        const double off = std::max(0.0, (middles.back() - middles.front() - double(whole) * (n - 1)) / 2);
        const double at = middles.front() + off;
        cell = std::min({whole, int(2 * at), int(2 * (double(line.size()) - at - double(whole) * (n - 1)))}), gap = whole - cell;
        first = int(std::floor(at - cell / 2.0));
        return cell > 0 && first >= 0 && first + whole * (n - 1) + cell <= int(line.size()) ? n : 1;
    };
    const int columns = parts(across), rows = parts(down);
    SheetGrid own;
    own.columns = spaced(across, own.left, own.cellW, own.gapX), own.rows = spaced(down, own.top, own.cellH, own.gapY);
    g.columns = columns, g.rows = rows, g.fit(w, h);
    // (the same number of them: an edge around the sheet makes the even ones too large)
    const auto better = [](int n, int cell, int gap, int even, int size) { return n > even || (n > 1 && n == even && size / n - cell - gap > size / n / 8); };
    if (better(own.columns, own.cellW, own.gapX, columns, w)) g.columns = own.columns, g.left = own.left, g.cellW = own.cellW, g.gapX = own.gapX;
    if (better(own.rows, own.cellH, own.gapY, rows, h)) g.rows = own.rows, g.top = own.top, g.cellH = own.cellH, g.gapY = own.gapY;
    return g;
}

std::string sheetLayer(const std::string& name) {
    std::string n = lowered(name), found;
    size_t best = 0;
    const auto letter = [&](size_t i) { return i < n.size() && n[i] >= 'a' && n[i] <= 'z'; };
    for (const std::string& l : animArtLayers())
        for (size_t at = n.find(l); at != std::string::npos; at = n.find(l, at + 1))
            if (!(at && letter(at - 1)) && !letter(at + l.size()) && at + 1 > best) best = at + 1, found = l;  // (the last one: "ghost bright diffuse")
    return found;
}

bool clearBackground(ArtPicture& p) {
    if (p.empty()) return false;
    for (size_t i = 3; i < p.rgba.size(); i += 4)
        if (p.rgba[i] != 255) return false;
    const uint8_t c[3] = {p.rgba[0], p.rgba[1], p.rgba[2]};
    for (size_t i = 0; i + 3 < p.rgba.size(); i += 4)
        if (std::memcmp(&p.rgba[i], c, 3) == 0) std::memset(&p.rgba[i], 0, 4);
    return true;
}

// --- What a sheet does not have -------------------------------------------------------------------------------------------------

void repeatFrames(AnimArt& art, int frames, bool turns) {
    const int have = art.frames;
    if (have <= 0 || frames <= have) return;
    const auto from = [&](int f) {
        if (!turns) return f % have;
        return have < 17 ? f % 17 * have / 17 : f % 17 + 17 * (f / 17 % (have / 17));
    };
    for (auto& [layer, list] : art.layers) {
        list.resize(size_t(have));
        for (int f = have; f < frames; ++f) list.push_back(AnimArt::Frame(list[size_t(from(f))]));
    }
    art.frames = frames;
}

namespace {
// The rows that a picture has something in, and how far these are spread.
struct Rows {
    int last = -1;
    double spread = 0;
};
Rows rowsOf(const ArtPicture& p) {
    Rows r;
    double n = 0, sum = 0, squares = 0;
    for (int y = 0; y < p.height; ++y)
        for (int x = 0; x < p.width; ++x)
            if (p.at(x, y)[3] > 127) r.last = y, ++n, sum += y, squares += double(y) * y;
    if (n > 0) r.spread = std::sqrt(std::max(0.0, squares / n - sum / n * (sum / n)));
    return r;
}
}  // namespace

ShadowShape shadowShape(const AnimArt& art, const AnimArt& shadow) {
    ShadowShape s;
    std::vector<double> heights, drops;
    double color[4] = {}, seen = 0;
    for (int f = 0; f < std::min({art.frames, shadow.frames, 17}); ++f) {
        const ArtPicture a = art.whole("diffuse", f), b = shadow.whole("diffuse", f);
        const Rows ra = rowsOf(a), rb = rowsOf(b);
        if (ra.last < 0 || rb.last < 0 || ra.spread < 1) continue;
        heights.push_back(rb.spread / ra.spread);
        drops.push_back((rb.last - b.height / 2.0) / shadow.scale - (ra.last - a.height / 2.0) / art.scale);
        for (size_t i = 0; i + 3 < b.rgba.size(); i += 4)
            if (b.rgba[i + 3] > 127) {
                for (int k = 0; k < 4; ++k) color[k] += b.rgba[i + size_t(k)];
                ++seen;
            }
    }
    if (heights.empty()) return s;
    const auto middle = [](std::vector<double>& v) { return std::nth_element(v.begin(), v.begin() + long(v.size() / 2), v.end()), v[v.size() / 2]; };
    s.height = std::clamp(middle(heights) * art.scale / shadow.scale, 0.1, 1.2), s.drop = std::clamp(middle(drops), -64.0, 64.0);
    for (int k = 0; k < 4; ++k) s.color[k] = uint8_t(std::lround(color[k] / seen));
    return s;
}

AnimArt shadowArt(const AnimArt& art, const ShadowShape& shape) {
    AnimArt out;
    out.scale = art.scale, out.declared = art.declared;
    out.width = art.width, out.height = art.height, out.boxWidth = art.boxWidth, out.boxHeight = art.boxHeight;
    // (room for it, with the same middle, up to the size that a .grp file can have)
    const int drop = int(std::lround(shape.drop * art.scale)), edge = std::clamp((256 * art.scale - art.height) / 2, 0, std::abs(drop) + 1);
    for (int f = 0; f < art.frames; ++f) {
        const ArtPicture a = art.whole("diffuse", f);
        ArtPicture b = ArtPicture::blank(std::max(1, art.width), std::max(1, art.height) + 2 * edge);
        const int foot = rowsOf(a).last;
        if (foot >= 0)
            for (int y = 0; y < b.height; ++y) {
                const double from = foot + (y - edge - foot - drop) / shape.height;
                const int y0 = int(std::floor(from));
                const double part = from - y0;
                if (y0 < -1 || y0 >= a.height) continue;
                for (int x = 0; x < b.width; ++x) {
                    const double v = (y0 >= 0 ? a.at(x, y0)[3] : 0) * (1 - part) + (y0 + 1 < a.height ? a.at(x, y0 + 1)[3] : 0) * part;
                    if (v < 1) continue;
                    uint8_t* q = b.at(x, y);
                    std::copy_n(shape.color, 3, q), q[3] = uint8_t(std::lround(v * shape.color[3] / 255));
                }
            }
        setArtPicture(out, "diffuse", f, b);
    }
    out.frames = art.frames;
    return out;
}

// --- .grp --------------------------------------------------------------------------------------------------------------------

uint8_t GrpColors::nearest(const uint8_t* rgb, bool player) const {
    int best = INT_MAX;
    uint8_t found = 0;
    const auto look = [&](uint8_t k) {
        if (size_t(k) * 4 + 3 >= palette.size()) return;
        const int r = int(rgb[0]) - palette[size_t(k) * 4], g = int(rgb[1]) - palette[size_t(k) * 4 + 1], b = int(rgb[2]) - palette[size_t(k) * 4 + 2];
        if (const int d = 3 * r * r + 5 * g * g + 2 * b * b; d < best) best = d, found = k;
    };
    if (player)
        for (uint8_t k = 8; k < 16; ++k) look(k);
    else
        for (const uint8_t k : usable) look(k);
    return found;
}

bool artGrp(const AnimArt& from, const GrpColors& colors, Grp& out, std::string& error) {
    const AnimArt a = scaledArt(from, 1);
    out = {};
    if (!a.layers.contains("diffuse") || a.frames <= 0 || a.frames > 0xFFFF) return error = "there are no pictures", false;
    if (a.width > 256 || a.height > 256) return error = "the pictures are too large for a .grp file (256 x 256)", false;
    out.width = uint16_t(a.width), out.height = uint16_t(a.height);
    std::unordered_map<uint32_t, uint8_t> known;
    const bool team = a.layers.contains("teamcolor");
    for (int f = 0; f < a.frames; ++f) {
        const ArtPicture p = a.whole("diffuse", f), t = team ? a.whole("teamcolor", f) : ArtPicture{};
        int x0 = p.width, y0 = p.height, x1 = 0, y1 = 0;
        for (int y = 0; y < p.height; ++y)
            for (int x = 0; x < p.width; ++x)
                if (p.at(x, y)[3] >= 128) x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x + 1), y1 = std::max(y1, y + 1);
        Grp::Frame g;
        if (x0 >= x1) {  // (an empty frame: one see-through pixel)
            g.width = g.height = 1, g.pixels.assign(1, 0);
            out.frames.push_back(std::move(g));
            continue;
        }
        x1 = std::min(x1, x0 + 255), y1 = std::min(y1, y0 + 255);  // (a frame has one byte for its size)
        g.x = uint8_t(x0), g.y = uint8_t(y0), g.width = uint8_t(x1 - x0), g.height = uint8_t(y1 - y0);
        g.pixels.assign(size_t(g.width) * g.height, 0);
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) {
                const uint8_t* q = p.at(x, y);
                if (q[3] < 128) continue;
                const bool player = team && t.at(x, y)[3] >= 128 && t.at(x, y)[0] >= 128;
                auto [it, fresh] = known.try_emplace(uint32_t(q[0]) | uint32_t(q[1]) << 8 | uint32_t(q[2]) << 16 | uint32_t(player) << 24);
                if (fresh) it->second = colors.nearest(q, player);
                g.pixels[size_t(y - y0) * g.width + size_t(x - x0)] = it->second;
            }
        out.frames.push_back(std::move(g));
    }
    return true;
}

bool writeGrp(const Grp& grp, Bytes& out, std::string& error) {
    const size_t count = grp.frames.size();
    if (!count || count > 0xFFFF) return error = "there are no pictures", false;
    const auto put16 = [&](size_t at, size_t v) { out[at] = uint8_t(v), out[at + 1] = uint8_t(v >> 8); };
    out.assign(6 + count * 8, 0);
    put16(0, count), put16(2, grp.width), put16(4, grp.height);
    std::unordered_multimap<std::string, size_t> known;  // (a frame's lines, and where they are)
    for (size_t f = 0; f < count; ++f) {
        const Grp::Frame& g = grp.frames[f];
        if (g.pixels.size() != size_t(g.width) * g.height) return error = "a frame is damaged", false;
        std::string lines(size_t(g.height) * 2, '\0');
        for (int y = 0; y < g.height; ++y) {
            if (lines.size() > 0xFFFF) return error = "frame " + std::to_string(f) + " is too large for a .grp file", false;
            lines[size_t(y) * 2] = char(lines.size()), lines[size_t(y) * 2 + 1] = char(lines.size() >> 8);
            const uint8_t* p = g.pixels.data() + size_t(y) * g.width;
            for (int x = 0; x < g.width;) {
                const auto same = [&](int from, int most) {
                    int n = 1;
                    while (from + n < g.width && n < most && p[from + n] == p[from]) ++n;
                    return n;
                };
                if (!p[x]) {
                    const int n = same(x, 127);
                    lines += char(0x80 | n), x += n;
                } else if (const int n = same(x, 63); n > 2) {
                    lines += char(0x40 | n), lines += char(p[x]), x += n;
                } else {
                    int to = x + 1;
                    while (to < g.width && to - x < 63 && p[to] && same(to, 3) < 3) ++to;
                    lines += char(to - x), lines.append(reinterpret_cast<const char*>(p + x), size_t(to - x)), x = to;
                }
            }
        }
        const size_t head = 6 + f * 8;
        out[head] = g.x, out[head + 1] = g.y, out[head + 2] = g.width, out[head + 3] = g.height;
        // (the same bytes with another width would be another picture)
        const std::string key = lines + char(g.width) + char(g.height);
        size_t at = 0;
        if (const auto it = known.find(key); it != known.end()) at = it->second;
        else at = out.size(), known.emplace(key, at), out.insert(out.end(), lines.begin(), lines.end());
        put16(head + 4, at), put16(head + 6, at >> 16);
    }
    return true;
}

int addTblString(Bytes& tbl, const std::string& text) {
    if (tbl.size() < 2) return 0;
    const size_t count = size_t(tbl[0]) | size_t(tbl[1]) << 8, table = 2 + count * 2;
    if (count >= 0xFFFF || tbl.size() < table || tbl.size() + 2 > 0xFFFF) return 0;
    Bytes out;
    const auto add16 = [&](size_t v) { out.push_back(uint8_t(v)), out.push_back(uint8_t(v >> 8)); };
    add16(count + 1);
    for (size_t i = 0; i < count; ++i) {
        const size_t at = size_t(tbl[2 + i * 2]) | size_t(tbl[3 + i * 2]) << 8;
        if (at < table || at + 2 > 0xFFFF) return 0;
        add16(at + 2);
    }
    // (a file whose last text has no end gets one)
    const bool open = tbl.size() > table && tbl.back() != 0;
    if (tbl.size() + 2 + size_t(open) > 0xFFFF) return 0;
    add16(tbl.size() + 2 + size_t(open));
    out.insert(out.end(), tbl.begin() + long(table), tbl.end());
    if (open) out.push_back(0);
    out.insert(out.end(), text.begin(), text.end()), out.push_back(0);
    tbl = std::move(out);
    return int(count + 1);
}

}  // namespace stardraft
