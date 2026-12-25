#include "skin.h"

#include <stb_image.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <sstream>

#include "skin_paint.h"
#include "theme.h"

namespace stardraft::kit_sdl {
namespace {
struct Piece {
    draw::Rect src;
    int l = 0, t = 0, r = 0, b = 0, outset = 0;
    bool stretch = false;  // the middle rows stretch (a button's gradient), not repeat
};
struct Skin {
    bool on = false;
    float density = 2;
    draw::Bitmap atlas;
    std::map<std::string, draw::Color> tokens;
    std::map<std::string, Piece> patches, tiles;
    std::map<draw::Color, std::string> roles;
};
Skin& skin() {
    static auto* s = new Skin;
    return *s;
}
const Piece* find(const std::map<std::string, Piece>& m, const std::string& k) {
    const auto it = m.find(k);
    return it == m.end() ? nullptr : &it->second;
}
void patch(draw::Canvas& c, const Piece& p, draw::Rect r) {
    Skin& s = skin();
    const float ui = kit::theme().dpi / 96.f;
    const int out = int(std::lround(p.outset * ui));
    r = {r.left - out, r.top - out, r.right + out, r.bottom + out};
    const int w = r.width(), h = r.height();
    if (w <= 0 || h <= 0) return;
    // The corners get smaller together when the box is smaller than two of them.
    const float k = std::min({1.f, w / ((p.l + p.r) * ui), h / ((p.t + p.b) * ui)});
    const auto px = [&](int v) { return int(std::lround(v * ui * k)); };
    const auto sp = [&](int v) { return int(std::lround(v * s.density)); };
    const int dx[4] = {r.left, r.left + px(p.l), r.right - px(p.r), r.right}, dy[4] = {r.top, r.top + px(p.t), r.bottom - px(p.b), r.bottom};
    const int sx[4] = {p.src.left, p.src.left + sp(p.l), p.src.right - sp(p.r), p.src.right}, sy[4] = {p.src.top, p.src.top + sp(p.t), p.src.bottom - sp(p.b), p.src.bottom};
    const auto repeats = [&](int have, int src) { return have <= 0 ? 0 : std::max(1, int(std::lround(have / std::max(1.f, src / s.density * ui)))); };
    const int nx = repeats(dx[2] - dx[1], sx[2] - sx[1]), ny = p.stretch ? 1 : repeats(dy[2] - dy[1], sy[2] - sy[1]);
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 3; ++i) {
            if (dx[i + 1] <= dx[i] || dy[j + 1] <= dy[j]) continue;
            const int mx = i == 1 ? nx : 1, my = j == 1 ? ny : 1;
            for (int b = 0; b < my; ++b)
                for (int a = 0; a < mx; ++a)
                    c.bitmap(s.atlas, {sx[i], sy[j], sx[i + 1], sy[j + 1]},
                             {dx[i] + (dx[i + 1] - dx[i]) * a / mx, dy[j] + (dy[j + 1] - dy[j]) * b / my, dx[i] + (dx[i + 1] - dx[i]) * (a + 1) / mx,
                              dy[j] + (dy[j + 1] - dy[j]) * (b + 1) / my},
                             true);
        }
}
// The texture keeps its place in the window (`origin`: the view's), so that views side by side show one surface.
void tile(draw::Canvas& c, const Piece& p, draw::Rect r, int ox, int oy) {
    Skin& s = skin();
    const int w = std::max(1, int(std::lround(p.src.width() / s.density * kit::theme().dpi / 96.f))), h = w * p.src.height() / p.src.width();
    const auto floorTo = [](int v, int n) { return v - ((v % n) + n) % n; };
    c.pushClip(r);
    for (int y = floorTo(r.top + oy, h) - oy; y < r.bottom; y += h)
        for (int x = floorTo(r.left + ox, w) - ox; x < r.right; x += w) c.bitmap(s.atlas, p.src, {x, y, x + w, y + h}, true);
    c.popClip();
}
}  // namespace

bool loadSkin(const std::string& folder) {
    Skin& s = skin();
    std::ifstream in(folder + "/skin.txt");
    if (!in) return false;
    for (std::string line; std::getline(in, line);) {
        std::istringstream ls(line);
        std::string kind, name;
        ls >> kind;
        if (kind == "density") ls >> s.density;
        else if (kind == "token") {
            int r = 0, g = 0, b = 0;
            ls >> name >> r >> g >> b;
            s.tokens[name] = draw::rgb(r, g, b);
        } else if (kind == "patch" || kind == "tile") {
            Piece p;
            int x = 0, y = 0, w = 0, h = 0;
            ls >> name >> x >> y >> w >> h >> p.l >> p.t >> p.r >> p.b >> p.outset >> p.stretch;
            p.src = {x, y, x + w, y + h};
            (kind == "tile" ? s.tiles : s.patches)[name] = p;
        }
    }
    for (const auto& [name, col] : s.tokens)
        if (s.patches.count(name) || s.tiles.count(name)) s.roles[col] = name;
    int w = 0, h = 0, n = 0;
    if (unsigned char* px = stbi_load((folder + "/atlas.png").c_str(), &w, &h, &n, 4)) {
        s.atlas.resize(w, h);
        for (int i = 0; i < w * h; ++i) {
            const unsigned a = px[i * 4 + 3];
            s.atlas.pixels()[i] = a << 24 | (px[i * 4 + 2] * a / 255) << 16 | (px[i * 4 + 1] * a / 255) << 8 | (px[i * 4] * a / 255);
        }
        s.atlas.changed();
        stbi_image_free(px);
    } else {
        s.roles.clear(), s.patches.clear(), s.tiles.clear();
    }
    return s.on = true;
}
bool skinToken(const char* name, draw::Color& c) {
    const auto it = skin().tokens.find(name);
    return it != skin().tokens.end() && (c = it->second, true);
}
bool skinHas(const char* role) { return skin().patches.count(role) != 0; }
void drawSkinPatch(draw::Canvas& c, const char* role, draw::Rect r) {
    if (const Piece* p = find(skin().patches, role)) patch(c, *p, r);
}
bool skinFill(draw::Canvas& c, draw::Rect r, draw::Color col, int ox, int oy) {
    Skin& s = skin();
    const auto role = s.roles.find(col);
    if (role == s.roles.end() || r.width() < 8 || r.height() < 8) return false;
    if (const Piece* p = find(s.tiles, role->second)) return tile(c, *p, r, ox, oy), true;
    if (const Piece* p = find(s.patches, role->second)) return patch(c, *p, r), true;
    return false;
}
// True only for a picture with an edge of its own: a box on a texture keeps the line that the theme gives it.
bool skinBox(draw::Canvas& c, draw::Rect r, draw::Color fill, int ox, int oy) {
    return skinFill(c, r, fill, ox, oy);
}
bool skinEdged(draw::Color fill) {
    const auto role = skin().roles.find(fill);
    return role != skin().roles.end() && skin().patches.count(role->second) != 0;
}
}  // namespace stardraft::kit_sdl
