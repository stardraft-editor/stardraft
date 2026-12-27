#include "stardraft/map_notes.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <random>
#include <set>
#include <string_view>

#include "json.h"
#include <stb_image_write.h>  // (made in terrain.cpp)

namespace stardraft {

namespace {
constexpr int kVersion = 2;  // (2: images, names, locks and levels)
constexpr int kReach = 1 << 17;  // (the places a file may give, map pixels)

int whole(const Json* j, int def, int lo, int hi) {
    if (!j || j->type != Json::Type::Number || !std::isfinite(j->n)) return def;
    return int(std::lround(std::clamp(j->n, double(lo), double(hi))));
}

std::string colorText(uint32_t c) {
    char t[8];
    std::snprintf(t, sizeof t, "#%06x", unsigned(c & 0xFFFFFF));
    return t;
}
uint32_t colorOf(const std::string& t) {
    unsigned v = 0xFFFFFF;
    if (t.size() == 7 && t[0] == '#' && std::from_chars(t.data() + 1, t.data() + 7, v, 16).ptr != t.data() + 7) v = 0xFFFFFF;
    return v;
}

// At most `n` bytes, no letter cut in two.
std::string shortText(std::string t, size_t n) {
    if (t.size() <= n) return t;
    while (n > 0 && (uint8_t(t[n]) & 0xC0) == 0x80) --n;
    t.resize(n);
    return t;
}

double lineDistance2(double px, double py, std::pair<int, int> a, std::pair<int, int> b) {
    const double dx = b.first - a.first, dy = b.second - a.second, len = dx * dx + dy * dy;
    const double t = len > 0 ? std::clamp(((px - a.first) * dx + (py - a.second) * dy) / len, 0.0, 1.0) : 0;
    const double ex = a.first + t * dx - px, ey = a.second + t * dy - py;
    return ex * ex + ey * ey;
}

bool inside(const MapNote::Points& p, double x, double y) {  // (nonzero: a part that is drawn twice is inside too)
    int wind = 0;
    for (size_t i = 0; i < p.size(); ++i) {
        const auto &a = p[i], &b = p[(i + 1) % p.size()];
        if ((a.second <= y) == (b.second <= y)) continue;
        const double at = a.first + (y - a.second) * double(b.first - a.first) / double(b.second - a.second);
        if (at > x) wind += b.second > a.second ? 1 : -1;
    }
    return wind != 0;
}
}  // namespace

Bytes MapNotes::serialize() const {
    const bool plain = std::none_of(items.begin(), items.end(), [](const MapNote& n) { return n.kind == MapNote::Kind::Image || n.locked || n.level || !n.name.empty(); });
    std::string o = "{\"version\": " + std::to_string(plain ? 1 : kVersion) + ", \"notes\": [";
    const auto field = [&](const char* name, const std::string& v) { o += std::string(", \"") + name + "\": " + v; };
    for (size_t i = 0; i < items.size(); ++i) {
        const MapNote& n = items[i];
        o += i ? ",\n" : "\n";
        if (n.kind == MapNote::Kind::Text) {
            o += "{\"kind\": \"text\"";
            field("id", std::to_string(n.id));
            field("color", quote(colorText(n.color))), field("x", std::to_string(n.x)), field("y", std::to_string(n.y));
            field("size", std::to_string(n.size)), field("background", n.background ? "true" : "false"), field("shadow", n.shadow ? "true" : "false");
            field("text", quote(n.text));
        } else if (n.kind == MapNote::Kind::Image) {
            o += "{\"kind\": \"image\"";
            field("id", std::to_string(n.id)), field("picture", std::to_string(n.picture));
            field("x", std::to_string(n.x)), field("y", std::to_string(n.y)), field("width", std::to_string(n.w)), field("height", std::to_string(n.h));
            field("transparency", std::to_string(n.transparency));
        } else {
            o += "{\"kind\": \"line\"";
            field("id", std::to_string(n.id));
            field("color", quote(colorText(n.color))), field("width", std::to_string(n.width));
            if (n.closed) field("closed", "true"), field("fill", std::to_string(n.fill));
            std::string p = "[";
            for (size_t k = 0; k < n.pts.size(); ++k)
                p += (k ? "," : "") + std::to_string(n.pts[k].first) + "," + std::to_string(n.pts[k].second);
            field("points", p + "]");
        }
        if (!n.name.empty()) field("name", quote(n.name));
        if (n.locked) field("locked", "true");
        if (n.level) field("level", std::to_string(n.level));
        o += "}";
    }
    o += "\n]}\n";
    return Bytes(o.begin(), o.end());
}

bool MapNotes::parse(const Bytes& data, MapNotes& out) {
    out.items.clear();
    const std::string text(data.begin(), data.end());
    JsonParser p{text};
    const Json j = p.value();
    if (!p.ok || j.type != Json::Type::Object || whole(j.get("version"), 1, 0, 1 << 20) > kVersion) return false;
    std::set<uint32_t> ids;
    uint32_t next = 1;
    const Json* list = j.get("notes");
    if (!list || list->type != Json::Type::Array) return false;
    for (const Json& it : list->items) {
        if (out.items.size() >= kMaxNotes) break;
        if (it.type != Json::Type::Object) continue;
        MapNote n;
        n.color = colorOf(it.str("color"));
        const std::string kind = it.str("kind");
        if (kind == "text") {
            n.kind = MapNote::Kind::Text;
            n.x = whole(it.get("x"), 0, -kReach, kReach), n.y = whole(it.get("y"), 0, -kReach, kReach);
            n.size = whole(it.get("size"), 24, kMinText, kMaxText);
            n.background = it.boolean("background", false), n.shadow = it.boolean("shadow", true);
            n.text = shortText(it.str("text"), kMaxLetters);
            if (n.text.empty()) continue;
        } else if (kind == "image") {
            n.kind = MapNote::Kind::Image;
            n.color = 0xFFFFFF;
            n.x = whole(it.get("x"), 0, -kReach, kReach), n.y = whole(it.get("y"), 0, -kReach, kReach);
            n.w = whole(it.get("width"), 0, 0, kReach), n.h = whole(it.get("height"), 0, 0, kReach);
            n.transparency = whole(it.get("transparency"), 0, 0, 100);
            if (const Json* id = it.get("picture"); id && id->type == Json::Type::Number && id->n >= 1 && id->n <= 4294967295.0) n.picture = uint32_t(id->n);
            if (!n.picture || !n.w || !n.h) continue;
        } else if (kind == "line") {
            n.width = whole(it.get("width"), 4, 1, kMaxWidth);
            n.closed = it.boolean("closed", false);
            n.fill = n.closed ? whole(it.get("fill"), 0, 0, 100) : 0;
            const Json* pts = it.get("points");
            if (!pts || pts->type != Json::Type::Array) continue;
            const size_t count = std::min(pts->items.size() / 2, kMaxPoints);
            for (size_t k = 0; k < count; ++k)
                n.pts.push_back({whole(&pts->items[2 * k], 0, -kReach, kReach), whole(&pts->items[2 * k + 1], 0, -kReach, kReach)});
            if (n.pts.empty()) continue;
        } else continue;
        n.name = shortText(it.str("name"), kMaxName), n.locked = it.boolean("locked", false);
        n.level = whole(it.get("level"), 0, -kMaxLevel, kMaxLevel);
        if (const Json* id = it.get("id"); id && id->type == Json::Type::Number && id->n >= 1 && id->n <= 4294967295.0) n.id = uint32_t(id->n);
        while (!n.id || !ids.insert(n.id).second) n.id = next++;  // (a file made by hand: the same ids each time)
        out.items.push_back(std::move(n));
    }
    out.sort();
    return true;
}

void MapNotes::sort() {
    std::stable_sort(items.begin(), items.end(), [](const MapNote& a, const MapNote& b) { return a.level < b.level; });
}

void MapNotes::reorder(const std::vector<int>& which, size_t to) {
    std::set<int> move;
    for (int i : which)
        if (i >= 0 && size_t(i) < items.size()) move.insert(i);
    if (move.empty()) return;
    std::vector<MapNote> next, moved;
    size_t at = 0;
    for (size_t i = 0; i < items.size(); ++i) {
        if (move.count(int(i))) moved.push_back(items[i]);
        else next.push_back(items[i]);
        if (i < to) at = next.size();
    }
    // (levels between those of the notes around: only the moved ones change, so that a shared map sends no others)
    const int64_t count = int64_t(moved.size()), step = 1024;
    const bool over = at > 0, under = at < next.size();
    const int64_t low = over ? next[at - 1].level : under ? next[at].level - (count + 1) * step : 0;
    const int64_t high = under ? next[at].level : low + (count + 1) * step;
    const bool fits = high - low > count && low >= -kMaxLevel && high <= kMaxLevel;
    for (int64_t k = 0; k < count; ++k) moved[size_t(k)].level = fits ? int(low + (high - low) * (k + 1) / (count + 1)) : 0;
    next.insert(next.begin() + long(at), moved.begin(), moved.end());
    if (!fits)
        for (size_t i = 0; i < next.size(); ++i) next[i].level = int(i) * int(step);
    items = std::move(next);
}

void MapNotes::giveIds() {
    static std::mt19937 rng{std::random_device{}()};
    std::set<uint32_t> ids;
    for (MapNote& n : items)
        while (!n.id || !ids.insert(n.id).second) n.id = uint32_t(rng());
}

// u32 id, u8 what (1: text, 2: closed, 4: background, 8: shadow, 16: image, 32: a picture (packNotePicture), 64: more), the
// color's 3 bytes; with more: the level, the lock, the name's length and its bytes; then a line: its width, its fill, its
// points (each from the one before it); a text: x, y, its size, its bytes; an image: x, y, its size, its transparency, u32 its
// picture. Numbers: 7 bits a byte, the sign in the lowest.
Bytes packNote(const MapNote& n) {
    Bytes b;
    const auto num = [&](int v) {
        for (uint32_t u = uint32_t(v) << 1 ^ uint32_t(v >> 31);; u >>= 7) {
            b.push_back(uint8_t((u & 127) | (u > 127 ? 128 : 0)));
            if (u <= 127) return;
        }
    };
    const bool text = n.kind == MapNote::Kind::Text, image = n.kind == MapNote::Kind::Image, more = n.level || n.locked || !n.name.empty();
    for (int k = 0; k < 4; ++k) b.push_back(uint8_t(n.id >> (8 * k)));
    b.push_back(uint8_t((text ? 1 | (n.background ? 4 : 0) | (n.shadow ? 8 : 0) : image ? 16 : n.closed ? 2 : 0) | (more ? 64 : 0)));
    for (int k = 0; k < 3; ++k) b.push_back(uint8_t(n.color >> (8 * k)));
    if (more) {
        num(n.level), num(n.locked), num(int(n.name.size()));
        b.insert(b.end(), n.name.begin(), n.name.end());
    }
    if (image) {
        num(n.x), num(n.y), num(n.w), num(n.h), num(n.transparency);
        for (int k = 0; k < 4; ++k) b.push_back(uint8_t(n.picture >> (8 * k)));
        return b;
    }
    if (text) {
        num(n.x), num(n.y), num(n.size);
        b.insert(b.end(), n.text.begin(), n.text.end());
        return b;
    }
    num(n.width), num(n.fill);
    int x = 0, y = 0;
    for (const auto& [px, py] : n.pts) num(px - x), num(py - y), x = px, y = py;
    return b;
}

bool unpackNote(const uint8_t* p, size_t size, MapNote& out) {
    out = MapNote{};
    if (size < 8) return false;
    size_t at = 8;
    const auto num = [&](int& v, int lo, int hi) {
        uint32_t u = 0;
        for (int k = 0; k < 35; k += 7) {
            if (at >= size) return false;
            const uint8_t c = p[at++];
            u |= uint32_t(c & 127) << k;
            if (c < 128) {
                v = int(u >> 1) ^ -int(u & 1);
                return v >= lo && v <= hi;
            }
        }
        return false;
    };
    out.id = uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
    out.color = uint32_t(p[5]) | uint32_t(p[6]) << 8 | uint32_t(p[7]) << 16;
    if (!out.id || p[4] & 32) return false;
    if (p[4] & 64) {
        int locked = 0, letters = 0;
        if (!num(out.level, -MapNotes::kMaxLevel, MapNotes::kMaxLevel) || !num(locked, 0, 1) || !num(letters, 0, int(MapNotes::kMaxName))) return false;
        if (size - at < size_t(letters)) return false;
        out.locked = locked != 0;
        out.name.assign(p + at, p + at + letters), at += size_t(letters);
    }
    if (p[4] & 16) {
        out.kind = MapNote::Kind::Image;
        if (!num(out.x, -kReach, kReach) || !num(out.y, -kReach, kReach) || !num(out.w, 1, kReach) || !num(out.h, 1, kReach) || !num(out.transparency, 0, 100)) return false;
        if (size - at != 4) return false;
        for (int k = 0; k < 4; ++k) out.picture |= uint32_t(p[at + size_t(k)]) << (8 * k);
        if (!out.picture) return false;
    } else if (p[4] & 1) {
        out.kind = MapNote::Kind::Text, out.background = p[4] & 4, out.shadow = p[4] & 8;
        if (!num(out.x, -kReach, kReach) || !num(out.y, -kReach, kReach) || !num(out.size, MapNotes::kMinText, MapNotes::kMaxText)) return false;
        if (at >= size || size - at > MapNotes::kMaxLetters) return false;
        out.text.assign(p + at, p + size);
    } else {
        out.closed = p[4] & 2;
        if (!num(out.width, 1, MapNotes::kMaxWidth) || !num(out.fill, 0, out.closed ? 100 : 0)) return false;
        int x = 0, y = 0;
        while (at < size) {
            int dx = 0, dy = 0;
            if (out.pts.size() >= MapNotes::kMaxPoints || !num(dx, -2 * kReach, 2 * kReach) || !num(dy, -2 * kReach, 2 * kReach)) return false;
            x += dx, y += dy;
            if (std::abs(x) > kReach || std::abs(y) > kReach) return false;
            out.pts.push_back({x, y});
        }
        if (out.pts.empty()) return false;
    }
    const Bytes same = packNote(out);  // (one form only: two programs compare the bytes)
    return same.size() == size && std::equal(same.begin(), same.end(), p);
}

// --- Pictures ---------------------------------------------------------------------------------------------------------------

uint32_t notePictureId(const Bytes& file) {
    uint32_t h = 2166136261u;
    for (uint8_t b : file) h = (h ^ b) * 16777619u;
    return h ? h : 1;
}

constexpr std::string_view kPictureFiles = "stardraft\\note-picture-";
std::string notePictureFile(uint32_t id) {
    char t[12];
    std::snprintf(t, sizeof t, "%08x", unsigned(id));
    return std::string(kPictureFiles) + t;
}
bool isNotePictureFile(const std::string& name) { return name.size() == kPictureFiles.size() + 8 && name.starts_with(kPictureFiles); }

bool notePictureSize(const Bytes& f, int& width, int& height) {
    width = height = 0;
    if (f.size() > kMaxNotePicture) return false;
    const auto u16 = [&](size_t k) { return int(f[k]) << 8 | int(f[k + 1]); };
    static const uint8_t png[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    if (f.size() > 24 && std::equal(png, png + 8, f.begin())) {
        if (u16(16) || u16(20)) return false;
        width = u16(18), height = u16(22);
    } else if (f.size() > 4 && f[0] == 0xFF && f[1] == 0xD8) {
        for (size_t at = 2; at + 9 < f.size() && f[at] == 0xFF;) {
            const uint8_t m = f[at + 1];
            if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
                height = u16(at + 5), width = u16(at + 7);
                break;
            }
            at += 2 + size_t(u16(at + 2));
        }
    }
    return width > 0 && height > 0 && width <= kMaxNotePictureSide && height <= kMaxNotePictureSide;
}

bool makeNotePicture(const uint8_t* rgba, int width, int height, Bytes& out) {
    if (!rgba || width <= 0 || height <= 0) return false;
    const auto put = [](void* to, void* data, int n) {
        Bytes& b = *static_cast<Bytes*>(to);
        b.insert(b.end(), static_cast<uint8_t*>(data), static_cast<uint8_t*>(data) + n);
    };
    bool opaque = true;
    for (size_t i = 0, n = size_t(width) * size_t(height); i < n && opaque; ++i) opaque = rgba[4 * i + 3] == 255;
    for (double most = std::min(kMaxNotePictureSide, std::max(width, height)); most >= 16; most *= 0.8) {
        // Each pixel is the mean of those that it stands for, the transparent ones with less weight.
        const double by = most / std::max(width, height);
        const int w = std::max(1, int(std::lround(width * by))), h = std::max(1, int(std::lround(height * by)));
        Bytes px(size_t(w) * size_t(h) * 4);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const int x0 = int(int64_t(x) * width / w), x1 = std::max(x0 + 1, int(int64_t(x + 1) * width / w));
                const int y0 = int(int64_t(y) * height / h), y1 = std::max(y0 + 1, int(int64_t(y + 1) * height / h));
                uint64_t sum[4] = {};
                for (int sy = y0; sy < y1; ++sy)
                    for (int sx = x0; sx < x1; ++sx) {
                        const uint8_t* s = rgba + (size_t(sy) * size_t(width) + size_t(sx)) * 4;
                        for (int k = 0; k < 3; ++k) sum[k] += uint64_t(s[k]) * s[3];
                        sum[3] += s[3];
                    }
                uint8_t* d = px.data() + (size_t(y) * size_t(w) + size_t(x)) * 4;
                for (int k = 0; k < 3; ++k) d[k] = sum[3] ? uint8_t((sum[k] + sum[3] / 2) / sum[3]) : 0;
                d[3] = uint8_t(sum[3] / (uint64_t(x1 - x0) * uint64_t(y1 - y0)));
            }
        Bytes png, jpg;
        if (!stbi_write_png_to_func(put, &png, w, h, 4, px.data(), w * 4)) png.clear();
        if (opaque && !stbi_write_jpg_to_func(put, &jpg, w, h, 4, px.data(), 85)) jpg.clear();
        out = png.empty() || (!jpg.empty() && jpg.size() < png.size()) ? std::move(jpg) : std::move(png);
        if (!out.empty() && out.size() <= kMaxNotePicture) return true;
    }
    out.clear();
    return false;
}

std::vector<uint32_t> notePictures(const std::vector<MapNote>& notes) {
    std::set<uint32_t> ids;
    for (const MapNote& n : notes)
        if (n.kind == MapNote::Kind::Image) ids.insert(n.picture);
    return {ids.begin(), ids.end()};
}

Bytes packNotePicture(const Bytes& file) {
    const uint32_t id = notePictureId(file);
    Bytes b;
    for (int k = 0; k < 4; ++k) b.push_back(uint8_t(id >> (8 * k)));
    b.push_back(32);
    b.insert(b.end(), file.begin(), file.end());
    return b;
}
bool unpackNotePicture(const uint8_t* p, size_t n, uint32_t& id, Bytes& file) {
    if (n < 6 || p[4] != 32) return false;
    id = uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
    file.assign(p + 5, p + n);
    int w = 0, h = 0;
    return notePictureSize(file, w, h) && notePictureId(file) == id;
}

void moveNote(MapNote& n, int dx, int dy) {
    if (n.kind != MapNote::Kind::Stroke) n.x += dx, n.y += dy;
    for (auto& [x, y] : n.pts) x += dx, y += dy;
}

NoteBox noteBox(const MapNote& n) {
    if (n.kind == MapNote::Kind::Image) return {n.x, n.y, n.x + n.w, n.y + n.h};
    if (n.kind == MapNote::Kind::Text || n.pts.empty()) return {n.x, n.y, n.x, n.y};
    NoteBox b{n.pts[0].first, n.pts[0].second, n.pts[0].first, n.pts[0].second};
    for (const auto& [x, y] : n.pts) b.left = std::min(b.left, x), b.right = std::max(b.right, x), b.top = std::min(b.top, y), b.bottom = std::max(b.bottom, y);
    const int half = (n.width + 1) / 2;
    return {b.left - half, b.top - half, b.right + half, b.bottom + half};
}

bool noteHit(const MapNote& n, double x, double y, double slack) {
    if (n.kind == MapNote::Kind::Image) return x >= n.x - slack && x < n.x + n.w + slack && y >= n.y - slack && y < n.y + n.h + slack;
    if (n.kind == MapNote::Kind::Text || n.pts.empty()) return false;
    const double reach = n.width / 2.0 + slack;
    if (const NoteBox b = noteBox(n); x < b.left - slack || x > b.right + slack || y < b.top - slack || y > b.bottom + slack) return false;
    const size_t count = n.pts.size(), lines = count == 1 ? 1 : n.closed ? count : count - 1;
    for (size_t i = 0; i < lines; ++i)
        if (lineDistance2(x, y, n.pts[i], n.pts[(i + 1) % count]) <= reach * reach) return true;
    return n.closed && n.fill > 0 && inside(n.pts, x, y);
}

std::optional<std::vector<MapNote>> eraseNote(const MapNote& n, double x, double y, double radius) {
    if (n.kind == MapNote::Kind::Image || !noteHit(n, x, y, radius)) return std::nullopt;
    std::vector<MapNote> out;
    if (n.closed && n.fill > 0) return out;
    const double r = radius + n.width / 2.0;  // (the line's edge at the circle, not its middle)
    MapNote piece = n;
    piece.pts.clear(), piece.closed = false, piece.fill = 0;
    const auto put = [&](double px, double py) {
        const std::pair<int, int> q{int(std::lround(px)), int(std::lround(py))};
        if (piece.pts.empty() || piece.pts.back() != q) piece.pts.push_back(q);
    };
    const auto end = [&] {
        if (piece.pts.size() > 1) out.push_back(piece);
        piece.pts.clear();
    };
    const size_t count = n.pts.size(), lines = n.closed ? count : count - 1;
    for (size_t i = 0; i < lines; ++i) {
        const auto [ax, ay] = n.pts[i];
        const auto [bx, by] = n.pts[(i + 1) % count];
        const double dx = bx - ax, dy = by - ay, fx = ax - x, fy = ay - y;
        const double a = dx * dx + dy * dy, b = fx * dx + fy * dy, c = fx * fx + fy * fy - r * r, d = b * b - a * c;
        double t0 = 2, t1 = 2;  // (the part of this line in the circle)
        if (a <= 0) {
            if (c <= 0) t0 = 0, t1 = 1;
        } else if (d > 0) {
            t0 = (-b - std::sqrt(d)) / a, t1 = (-b + std::sqrt(d)) / a;
        }
        if (t0 >= 1 || t1 <= 0) {
            put(ax, ay), put(bx, by);
            continue;
        }
        if (t0 > 0) put(ax, ay), put(ax + t0 * dx, ay + t0 * dy);
        end();
        if (t1 < 1) put(ax + t1 * dx, ay + t1 * dy), put(bx, by);
    }
    end();
    // (a closed line: its last piece goes on into its first, where it started outside of the circle)
    if (n.closed && out.size() > 1 && out.front().pts.front() == n.pts.front() && out.back().pts.back() == n.pts.front()) {
        MapNote& last = out.back();
        last.pts.insert(last.pts.end(), out.front().pts.begin() + 1, out.front().pts.end());
        out.erase(out.begin());
    }
    return out;
}

MapNote::Points simplifyLine(const MapNote::Points& pts, double tolerance) {
    if (pts.size() < 3) return pts;
    std::vector<char> keep(pts.size(), 0);
    keep.front() = keep.back() = 1;
    std::vector<std::pair<size_t, size_t>> parts{{0, pts.size() - 1}};
    while (!parts.empty()) {
        const auto [a, b] = parts.back();
        parts.pop_back();
        double far = tolerance * tolerance;
        size_t at = 0;
        for (size_t i = a + 1; i < b; ++i)
            if (const double d = lineDistance2(pts[i].first, pts[i].second, pts[a], pts[b]); d > far) far = d, at = i;
        if (!at) continue;
        keep[at] = 1;
        parts.push_back({a, at}), parts.push_back({at, b});
    }
    MapNote::Points out;
    for (size_t i = 0; i < pts.size(); ++i)
        if (keep[i]) out.push_back(pts[i]);
    return out;
}

std::vector<std::array<NotePoint, 4>> fillPieces(const MapNote::Points& pts) {
    std::vector<std::array<NotePoint, 4>> out;
    const size_t n = pts.size();
    if (n < 3) return out;
    struct Side {
        double x0, y0, x1, y1;  // (y0 < y1)
        int way;
        double at(double y) const { return x0 + (y - y0) * (x1 - x0) / (y1 - y0); }
    };
    std::vector<Side> sides;
    std::vector<double> rows;
    for (size_t i = 0; i < n; ++i) {
        const auto &a = pts[i], &b = pts[(i + 1) % n];
        rows.push_back(a.second);
        if (a.second == b.second) continue;
        if (a.second < b.second) sides.push_back({double(a.first), double(a.second), double(b.first), double(b.second), 1});
        else sides.push_back({double(b.first), double(b.second), double(a.first), double(a.second), -1});
    }
    // The heights where a side starts, ends or crosses another one: between two of them no sides cross.
    std::sort(sides.begin(), sides.end(), [](const Side& a, const Side& b) { return a.y0 < b.y0; });
    for (size_t i = 0; i < sides.size(); ++i)
        for (size_t k = i + 1; k < sides.size() && sides[k].y0 < sides[i].y1; ++k) {
            const double top = sides[k].y0, bottom = std::min(sides[i].y1, sides[k].y1);
            const double d0 = sides[i].at(top) - sides[k].at(top), d1 = sides[i].at(bottom) - sides[k].at(bottom);
            if (d0 * d1 < 0) rows.push_back(top + (bottom - top) * d0 / (d0 - d1));
        }
    std::sort(rows.begin(), rows.end());
    rows.erase(std::unique(rows.begin(), rows.end(), [](double a, double b) { return b - a < 1e-6; }), rows.end());
    std::vector<const Side*> here;
    for (size_t r = 0; r + 1 < rows.size(); ++r) {
        const double top = rows[r], bottom = rows[r + 1], mid = (top + bottom) / 2;
        here.clear();
        for (const Side& s : sides) {
            if (s.y0 >= mid) break;
            if (s.y1 > mid) here.push_back(&s);
        }
        std::sort(here.begin(), here.end(), [mid](const Side* a, const Side* b) { return a->at(mid) < b->at(mid); });
        int wind = 0;
        const Side* from = nullptr;
        for (const Side* s : here) {
            if (!wind) from = s;
            wind += s->way;
            if (!wind && from)
                out.push_back({NotePoint{float(from->at(top)), float(top)}, NotePoint{float(s->at(top)), float(top)}, NotePoint{float(s->at(bottom)), float(bottom)},
                               NotePoint{float(from->at(bottom)), float(bottom)}});
        }
    }
    return out;
}

}  // namespace stardraft
