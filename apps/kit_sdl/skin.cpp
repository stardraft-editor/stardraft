#include "skin.h"

#include <stb_image.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <sstream>
#include <utility>
#include <vector>

#include "canvas_imgui.h"
#include "skin_paint.h"
#include "theme.h"

namespace stardraft::kit_sdl {
namespace {
struct Piece {
    draw::Rect src;
    int l = 0, t = 0, r = 0, b = 0, outset = 0;
    bool hollow = false;   // nothing in the middle (a frame): not drawn
    int stretch = 0;       // 1: the middle rows stretch (a button's gradient), not repeat; 2: the middle columns too
};
struct Stamp {
    std::string role;
    char side = 't';
    draw::Rect src;
};
struct Skin {
    float density = 2;
    draw::Bitmap atlas;
    std::map<std::string, draw::Color> tokens;
    std::map<std::string, Piece> patches, tiles;
    std::map<std::string, draw::Rect> insets;
    std::vector<Stamp> stamps;
    std::vector<SkinAccent> accents;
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
    const int nx = p.stretch == 2 ? 1 : repeats(dx[2] - dx[1], sx[2] - sx[1]), ny = p.stretch ? 1 : repeats(dy[2] - dy[1], sy[2] - sy[1]);
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 3; ++i) {
            if (dx[i + 1] <= dx[i] || dy[j + 1] <= dy[j] || (p.hollow && i == 1 && j == 1)) continue;
            const int mx = i == 1 ? nx : 1, my = j == 1 ? ny : 1;
            for (int b = 0; b < my; ++b)
                for (int a = 0; a < mx; ++a)
                    c.bitmap(s.atlas, {sx[i], sy[j], sx[i + 1], sy[j + 1]},
                             {dx[i] + (dx[i + 1] - dx[i]) * a / mx, dy[j] + (dy[j + 1] - dy[j]) * b / my, dx[i] + (dx[i + 1] - dx[i]) * (a + 1) / mx,
                              dy[j] + (dy[j + 1] - dy[j]) * (b + 1) / my},
                             true);
        }
}
// The texture keeps its place in the window (`origin`: the view's), so that views side by side show one surface. Each
// repeat is cut to `r` by its texture coordinates, not by a clip: a clip would end the draw call.
void tile(draw::Canvas& c, const Piece& p, draw::Rect r, int ox, int oy) {
    Skin& s = skin();
    const int w = std::max(1, int(std::lround(p.src.width() / s.density * kit::theme().dpi / 96.f))), h = std::max(1, w * p.src.height() / p.src.width());
    const auto floorTo = [](int v, int n) { return v - ((v % n) + n) % n; };
    const float W = float(s.atlas.width()), H = float(s.atlas.height());
    for (int y = floorTo(r.top + oy, h) - oy; y < r.bottom; y += h)
        for (int x = floorTo(r.left + ox, w) - ox; x < r.right; x += w) {
            const float x0 = float(std::max(x, r.left)), x1 = float(std::min(x + w, r.right)), y0 = float(std::max(y, r.top)), y1 = float(std::min(y + h, r.bottom));
            const auto u = [&](float v) { return (p.src.left + (v - x) * p.src.width() / w) / W; };
            const auto t = [&](float v) { return (p.src.top + (v - y) * p.src.height() / h) / H; };
            const draw::Canvas::PointF at[4] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}, uv[4] = {{u(x0), t(y0)}, {u(x1), t(y0)}, {u(x1), t(y1)}, {u(x0), t(y1)}};
            c.bitmapQuad(s.atlas, at, uv);
        }
}
// The ornaments in the middle of a frame's sides, only where the side has room for them.
void stamps(draw::Canvas& c, const std::string& role, draw::Rect r) {
    Skin& s = skin();
    const float k = kit::theme().dpi / 96.f / s.density;
    for (const Stamp& st : s.stamps) {
        if (st.role != role) continue;
        const int w = int(std::lround(st.src.width() * k)), h = int(std::lround(st.src.height() * k));
        const bool level = st.side == 't' || st.side == 'b';
        if ((level ? r.width() : r.height()) < 3 * (level ? w : h)) continue;
        const int x = st.side == 'l' ? r.left : st.side == 'r' ? r.right - w : (r.left + r.right - w) / 2;
        const int y = st.side == 't' ? r.top : st.side == 'b' ? r.bottom - h : (r.top + r.bottom - h) / 2;
        c.bitmap(s.atlas, st.src, {x, y, x + w, y + h}, true);
    }
}
}  // namespace

bool loadSkin(const std::string& folder, int accent) {
    const std::vector<unsigned char> text = programFile(folder + "/skin.txt"), picture = programFile(folder + "/atlas.png");
    int w = 0, h = 0, n = 0;
    unsigned char* px = text.empty() || picture.empty() ? nullptr : stbi_load_from_memory(picture.data(), int(picture.size()), &w, &h, &n, 4);
    if (!px) return false;
    Skin s;
    std::istringstream in(std::string(text.begin(), text.end()));
    for (std::string line; std::getline(in, line);) {
        std::istringstream ls(line);
        std::string kind, name;
        ls >> kind;
        if (kind == "density") ls >> s.density;
        else if (kind == "token") {
            int r = 0, g = 0, b = 0;
            ls >> name >> r >> g >> b;
            s.tokens[name] = draw::rgb(r, g, b);
        } else if (kind == "accent") {
            int r = 0, g = 0, b = 0;
            ls >> name >> r >> g >> b;
            s.accents.push_back({name, draw::rgb(r, g, b)});
        } else if (kind == "accentToken") {  // (after the tokens: a color that the chosen accent changes)
            int n2 = 0, r = 0, g = 0, b = 0;
            ls >> n2 >> name >> r >> g >> b;
            if (n2 == accent) s.tokens[name] = draw::rgb(r, g, b);
        } else if (kind == "inset") {
            draw::Rect& i = (ls >> name, s.insets[name]);
            ls >> i.left >> i.top >> i.right >> i.bottom;
        } else if (kind == "stamp") {
            Stamp st;
            int x = 0, y = 0, w = 0, h = 0;
            ls >> st.role >> st.side >> x >> y >> w >> h;
            st.src = {x, y, x + w, y + h};
            s.stamps.push_back(st);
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
    s.atlas.resize(w, h);
    for (int i = 0; i < w * h; ++i) {
        const unsigned a = px[i * 4 + 3];
        s.atlas.pixels()[i] = a << 24 | (px[i * 4 + 2] * a / 255) << 16 | (px[i * 4 + 1] * a / 255) << 8 | (px[i * 4] * a / 255);
    }
    stbi_image_free(px);
    // Another accent: accent<n>.png has the pixels that it changes (the others are clear), as large as the atlas.
    if (accent > 0) {
        const std::vector<unsigned char> over = programFile(folder + "/accent" + std::to_string(accent) + ".png");
        int ow = 0, oh = 0;
        unsigned char* o = over.empty() ? nullptr : stbi_load_from_memory(over.data(), int(over.size()), &ow, &oh, &n, 4);
        const bool fits = o && ow == w && oh == h;
        for (int i = 0; fits && i < w * h; ++i) {
            if (!o[i * 4 + 3]) continue;
            auto& to = s.atlas.pixels()[i];
            const unsigned a = to >> 24;
            to = a << 24 | (o[i * 4 + 2] * a / 255) << 16 | (o[i * 4 + 1] * a / 255) << 8 | (o[i * 4] * a / 255);
        }
        if (o) stbi_image_free(o);
        if (!fits) return false;
    }
    s.atlas.changed();
    for (auto& [name, p] : s.patches) {
        const auto sp = [&](int v) { return int(std::lround(v * s.density)); };
        p.hollow = true;
        for (int y = p.src.top + sp(p.t); y < p.src.bottom - sp(p.b) && p.hollow; ++y)
            for (int x = p.src.left + sp(p.l); x < p.src.right - sp(p.r) && p.hollow; ++x) p.hollow = (s.atlas.pixels()[y * w + x] >> 24) < 4;
    }
    skin() = std::move(s);
    return true;
}
void unloadSkin() { skin() = Skin{}; }
const std::vector<SkinAccent>& skinAccents() { return skin().accents; }
bool skinToken(const char* name, draw::Color& c) {
    const auto it = skin().tokens.find(name);
    return it != skin().tokens.end() && (c = it->second, true);
}
bool skinHas(const char* role) { return skin().patches.count(role) != 0; }
int skinHeight(const char* role) {
    const Piece* p = find(skin().patches, role);
    return p ? int(std::lround(p->src.height() / skin().density * kit::theme().dpi / 96.f)) : 0;
}
void drawSkinPatch(draw::Canvas& c, const char* role, draw::Rect r) {
    if (const Piece* p = find(skin().patches, role)) patch(c, *p, r), stamps(c, role, r);
}
draw::Rect skinInside(const char* role, draw::Rect r) {
    const auto i = skin().insets.find(role);
    if (i == skin().insets.end()) return r;
    const kit::Theme& th = kit::theme();
    const draw::Rect in{r.left + th.px(i->second.left), r.top + th.px(i->second.top), r.right - th.px(i->second.right), r.bottom - th.px(i->second.bottom)};
    return in.width() < th.px(120) || in.height() < th.px(120) ? r : in;  // (no room for a frame: the view has it all)
}
bool skinOn() { return !skin().patches.empty(); }
bool skinRole(draw::Canvas& c, const char* role, draw::Rect r, int ox, int oy) {
    if (const Piece* p = find(skin().tiles, role)) return tile(c, *p, r, ox, oy), true;
    if (const Piece* p = find(skin().patches, role)) return patch(c, *p, r), stamps(c, role, r), true;
    return false;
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
