// The drawings' data and code (drawing.h): the icons and letters of the game's files, the pixels of a drawing, the plan of a
// map's triggers, and generated/sddraw.eps.

#include "stardraft/drawing.h"

#include <algorithm>
#include <climits>
#include <cstring>
#include <functional>
#include <numeric>
#include <mutex>
#include <span>

#include "json.h"
#include "stardraft/effect_picture.h"
#include "stardraft/game_data.h"
#include "stardraft/sprites.h"
#include "stardraft/triggers.h"

namespace stardraft {

namespace {
// A pixel: image 953, frame 209 is one map pixel. In these draw functions it needs no unit and shows on any terrain.
constexpr int kPixelImage = 953, kPixelFrame = 209, kPixelDrop = 28;  // (the image has its pixel 28 below the sprite)
constexpr int kPairFrame = 210, kPairRight = 4;  // the pixel for two in one sprite: also one map pixel, and 4 to the right
constexpr uint8_t kLookDraw[kDrawLooks] = {17, 6, 13, 16, 10};
constexpr size_t kPoolOrder[kDrawKinds] = {0, 1, 2, 3, 5, 6, 7, 8, 10, 11, 12, 13, 4, 9};  // the game draws the first ones on top: the shadows are the last

// SD\font\fontN.fnt: "FONT", the first and last letter, the largest box; a 32-bit place for each letter: width, height, x, y,
// then bytes of a run of empty pixels (the upper 5 bits) and the value of the pixel after it (the lower 3; 0: none).
DrawFont readFont(const Bytes& b, int size) {
    DrawFont f;
    f.space = size == 8 ? 4 : size == 10 || size == 12 ? 5 : size == 14 ? 7 : 8;
    if (b.size() < 8) return f;
    const int lo = b[4], hi = b[5];
    for (int ch = std::max(lo, 33); ch <= std::min(hi, 126); ++ch) {
        const size_t at = 8 + size_t(ch - lo) * 4;
        if (at + 4 > b.size()) break;
        size_t p = size_t(b[at]) | size_t(b[at + 1]) << 8 | size_t(b[at + 2]) << 16 | size_t(b[at + 3]) << 24;
        if (!p || p > b.size() - 4) continue;
        const int w = b[p], h = b[p + 1], x0 = b[p + 2], y0 = b[p + 3];
        if (!w || !h || x0 + w > 31 || y0 + h > 31) continue;
        DrawFont::Letter l;
        l.width = x0 + w;
        l.shape = {x0 + w, y0 + h, std::vector<uint8_t>(size_t(x0 + w) * size_t(y0 + h))};
        bool any = false;
        int n = 0;
        for (p += 4; n < w * h && p < b.size(); ++p, ++n) {
            n += b[p] >> 3;
            const int v = b[p] & 7;
            // The small fonts have a shadow (7), the large ones smooth edges (3 and up): only the letter itself is drawn.
            if (!v || n >= w * h || (size <= 10 ? v == 7 : v > 2)) continue;
            l.shape.level[size_t(y0 + n / w) * size_t(l.shape.width) + size_t(x0 + n % w)] = 3, any = true;
        }
        if (!any) continue;
        f.line = std::max(f.line, l.shape.height);
        f.letters[char(ch)] = std::move(l);
    }
    return f;
}
// A command icon: its palette goes from bright (1) to dark.
DrawShape iconShape(const Grp::Frame& f) {
    DrawShape s{f.width, f.height, std::vector<uint8_t>(f.pixels.size())};
    for (size_t i = 0; i < f.pixels.size(); ++i) {
        const int v = f.pixels[i];
        s.level[i] = uint8_t(!v || v > 12 ? 0 : v <= 2 ? 3 : v <= 8 ? 2 : 1);
    }
    return s;
}
// The icons in frames of one size, `w` by `h` (the game's) or what the largest one needs: an icon's bright pixels are in the
// middle of its frame. A dark pixel that is then outside the frame goes (the edge of a few icons).
void centerIcons(std::vector<DrawShape>& icons, int w, int h) {
    struct Box {
        int left = INT_MAX, top = INT_MAX, right = -1, bottom = -1;  // (right and bottom: the last pixel)
        int width() const { return right - left + 1; }
        int height() const { return bottom - top + 1; }
    };
    const auto boxOf = [](const DrawShape& s, int least) {
        Box b;
        for (int y = 0; y < s.height; ++y)
            for (int x = 0; x < s.width; ++x)
                if (s.at(x, y) >= least) b.left = std::min(b.left, x), b.top = std::min(b.top, y), b.right = std::max(b.right, x), b.bottom = std::max(b.bottom, y);
        return b;
    };
    w = std::max(w, 1), h = std::max(h, 1);
    for (const DrawShape& s : icons)
        if (const Box b = boxOf(s, 1); b.right >= 0) w = std::max(w, b.width()), h = std::max(h, b.height());
    for (DrawShape& s : icons) {
        DrawShape to{w, h, std::vector<uint8_t>(size_t(w) * size_t(h))};
        const Box all = boxOf(s, 1), lit = boxOf(s, 2).right >= 0 ? boxOf(s, 2) : all;
        if (all.right >= 0) {
            const int dx = (w - lit.width()) / 2 - lit.left, dy = (h - lit.height()) / 2 - lit.top;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) to.level[size_t(y) * size_t(w) + size_t(x)] = s.at(x - dx, y - dy);
        }
        s = std::move(to);
    }
}
// How many pixels nearer than usual the letter `b` can be to `a`, as in "AV" and "To": where they are nearest, they keep the 2
// empty pixels that most pairs have (the letter's own shadow or smooth edge, and the one after it).
int kern(const DrawFont::Letter& a, const DrawFont::Letter& b) {
    int gap = 4;
    for (int y = 0; y < a.shape.height; ++y) {
        int r = a.shape.width - 1;
        while (r >= 0 && !a.shape.at(r, y)) --r;
        if (r < 0) continue;
        for (int q = y - 1; q <= y + 1; ++q) {
            int l = 0;
            while (l < b.shape.width && !b.shape.at(l, q)) ++l;
            if (l < b.shape.width) gap = std::min(gap, a.width + l - r);
        }
    }
    return std::clamp(gap - 2, 0, 2);
}
bool digit(char c) { return c >= '0' && c <= '9'; }

struct Bits {
    std::vector<uint32_t> words;
    int left = 0;
    size_t align() { return left = 0, words.size(); }
    void put(uint32_t v, int n) {
        for (int i = 0; i < n; ++i) {
            if (!left) words.push_back(0), left = 32;
            words.back() |= (v >> i & 1u) << (32 - left--);
        }
    }
    void run(uint32_t v) {  // Elias gamma
        int n = 0;
        while (v >> (n + 1)) ++n;
        put(0, n), put(1, 1);
        for (int i = n - 1; i >= 0; --i) put(v >> i, 1);
    }
};
std::string array(const std::vector<uint32_t>& v) {
    std::string s = "EUDArray(list(";
    for (size_t i = 0; i < v.size(); ++i) s += (i ? ", " : "") + std::to_string(v[i]);
    return s + (v.empty() ? "0))" : "))");
}
// (empty for a value that only the game knows: a value block)
std::string value(const TriggerCall& c, const TriggerDef& d, const char* name) {
    const int i = d.param(name);
    if (i >= 0 && size_t(i) < c.argBlocks.size() && !c.argBlocks[size_t(i)].empty()) return {};
    return i >= 0 && i < int(c.args.size()) ? c.args[size_t(i)] : std::string();
}
DrawLook lookOf(const std::string& color) { return color == "green" ? DrawLook::Green : color == "blue" ? DrawLook::Blue : DrawLook::White; }
// A button's frame (level 3): 0 none, 1 brackets, 2 whole. (The game's code, sd_drawButton, makes the same.)
int bracketArm(int width, int height) { return std::min(std::max(3, height / 5), width / 2); }
constexpr int kRound = 4;  // a whole frame's corners are round, as those of the game's menus (sd_dwButton does the same)
constexpr int kBadgeLeft = 3, kBadgeGap = 2;  // the empty pixels at the left of a button's icon, and between it and the text
DrawShape buttonShape(int width, int height, int frame, const std::string& letters, const DrawFont* font, char key, const DrawShape* icon = nullptr, bool top = false, uint8_t bright = 2) {
    DrawShape s{width, height, std::vector<uint8_t>(size_t(width) * size_t(height), 0)};
    const int arm = bracketArm(width, height);
    const auto set = [&](int x, int y, uint8_t level) { if (x >= 0 && y >= 0 && x < width && y < height) s.level[size_t(y) * size_t(width) + size_t(x)] = level; };
    const int cut = frame == 2 && width >= 3 * kRound && height >= 3 * kRound ? kRound : 0;
    for (int y = cut; frame && y < height - cut; ++y) set(0, y, 3), set(width - 1, y, 3);
    for (int x = cut; frame && x < width - cut; ++x)
        if (frame == 2 || x < arm || x >= width - arm) set(x, 0, 3), set(x, height - 1, 3);
    for (int k = 1; k < cut; ++k)  // (1, 3), (1, 2), (2, 1) and (3, 1) of each corner
        for (const int x : {k, width - 1 - k})
            for (const int y : {k == 1 ? 2 : 1, k == 1 ? 3 : 1}) set(x, y, 3), set(x, height - 1 - y, 3);
    // The icon has no dark pixels; its bright ones have the color of the hotkey's letter. With no text it is in the middle.
    const int iw = icon ? icon->width : 0, ih = icon ? icon->height : 0, line = font ? font->line : 0;
    const int from0 = icon && !top ? std::min(width, kBadgeLeft + iw + kBadgeGap) : 0, room = width - from0;
    std::string fits;
    for (const char c : font ? letters : std::string()) {
        if (drawTextShape(fits + c, *font).width > room) break;
        fits += c;
    }
    const int used = fits.empty() ? ih : top ? ih + line : ih, iy = (height - used) / 2;  // (less than 0: the frame's empty edge is outside a small button)
    const int ix = top || fits.empty() ? (width - iw) / 2 : kBadgeLeft;
    for (int y = 0; y < ih; ++y)
        for (int x = 0; x < iw; ++x)
            if (const uint8_t l = icon->at(x, y); l > 1) set(ix + x, iy + y, l == 3 ? bright : 1);
    if (!font) return s;
    const DrawShape text = drawTextShape(fits, *font);
    const size_t at = key ? fits.find_first_of(std::string{key, char(key + 32)}) : std::string::npos;
    const int from = at == std::string::npos ? -1 : drawTextShape(fits.substr(0, at), *font).width;
    const int to = from < 0 ? -1 : drawTextShape(fits.substr(0, at + 1), *font).width;
    const int x0 = from0 + (room - text.width) / 2, y0 = icon && top ? iy + ih : height > line ? (height - line) / 2 : 0;
    for (int y = 0; y < text.height; ++y)
        for (int x = 0; x < text.width; ++x)
            if (text.at(x, y)) set(x0 + x, y0 + y, x >= from && x < to ? 2 : 1);
    return s;
}
DrawShape boxShape(int width, int height, bool filled) {
    DrawShape s{width, height, std::vector<uint8_t>(size_t(width) * size_t(height), 1)};
    for (int y = 1; !filled && y < height - 1; ++y)
        for (int x = 1; x < width - 1; ++x) s.level[size_t(y) * size_t(width) + size_t(x)] = 0;
    return s;
}
}  // namespace

std::shared_ptr<const DrawArt> drawArt(const GameData& data) {
    static std::mutex lock;
    static uint64_t of = 0;
    static std::shared_ptr<const DrawArt> art;
    const std::lock_guard guard(lock);
    if (art && of == data.generation()) return art;
    auto now = std::make_shared<DrawArt>();
    Bytes b;
    std::string error;
    Grp grp;
    if ((data.readFile("unit\\cmdicons\\cmdicons.grp", b, error) || data.readFile("unit\\cmdbtns\\cmdicons.grp", b, error)) && grp.parse(b))
    {
        for (const Grp::Frame& f : grp.frames) now->icons.push_back(iconShape(f));
        centerIcons(now->icons, grp.width, grp.height);
    }
    for (const int size : {8, 10, 12, 14, 16}) {
        const std::string name = "font\\font" + std::to_string(size) + ".fnt";
        if (!data.readFile("SD\\" + name, b, error) && !data.readFile(name, b, error)) continue;
        if (DrawFont f = readFont(b, size); !f.letters.empty()) now->fonts[size] = std::move(f);
    }
    return of = data.generation(), art = std::move(now);
}

// The shadow pixels at an empty place: a thin outline has one next to a pixel, a strong one two, and a shadow one at the lower right of it.
static int edgeAt(const DrawShape& s, int x, int y, int outline) {
    if (!outline || s.at(x, y)) return 0;
    if (outline == kDrawShadow) return s.at(x - 1, y - 1) ? 1 : 0;
    return s.at(x - 1, y) || s.at(x + 1, y) || s.at(x, y - 1) || s.at(x, y + 1) ? outline : 0;
}
int drawImages(const DrawCounts& n) {
    int all = 0;
    for (size_t i = 0; i < n.size(); ++i) all += i < size_t(kDrawLooks) ? n[i] : 2 * n[i];
    return all;
}
DrawCounts DrawPicture::count(bool pairs) const {
    DrawCounts n{};
    const auto lit = [&](int x, int y) { const int l = shape.at(x, y); return l && looks[size_t(l - 1)] != DrawLook::None; };
    for (int y = -1; y <= shape.height; ++y)
        for (int x = -1; x <= shape.width; ++x) {
            if (lit(x, y)) ++n[size_t(looks[size_t(shape.at(x, y) - 1)])];
            else n[size_t(DrawLook::Shadow)] += edgeAt(shape, x, y, outline);
        }
    if (!pairs) return n;
    // As sd_dwPairs: from the top, each pixel takes the one below it when the two can have one sprite.
    for (int x = -1; x <= shape.width; ++x)
        for (int y = -1; y < shape.height; ++y) {
            const auto look = [&](int at) { return lit(x, at) ? int(looks[size_t(shape.at(x, at) - 1)]) : edgeAt(shape, x, at, outline) == 1 ? 4 : -1; };
            const int a = look(y), b = look(y + 1);
            if (a < 0 || b < 0 || (a != b && b != 4)) continue;
            ++n[size_t(a == b ? 5 + a : 10 + a)], --n[size_t(a)], --n[size_t(b)], ++y;
        }
    return n;
}
int DrawPicture::pixels() const {
    int n = 0;
    for (const int k : count()) n += k;  // (no pairs)
    return n;
}
std::vector<uint8_t> DrawPicture::rgba(int& width, int& height) const {
    static constexpr uint8_t kColors[kDrawLooks][4] = {{255, 255, 255, 255}, {255, 255, 255, 128}, {36, 152, 36, 255}, {40, 72, 200, 255}, {0, 0, 0, 128}};
    width = shape.width + 2, height = shape.height + 2;
    std::vector<uint8_t> out(size_t(width) * size_t(height) * 4);
    for (int y = -1; y <= shape.height; ++y)
        for (int x = -1; x <= shape.width; ++x) {
            uint8_t* p = &out[(size_t(y + 1) * size_t(width) + size_t(x + 1)) * 4];
            const int l = shape.at(x, y);
            if (l && looks[size_t(l - 1)] != DrawLook::None) std::copy_n(kColors[size_t(looks[size_t(l - 1)])], 4, p);
            else if (const int edge = edgeAt(shape, x, y, outline))
                std::copy_n(kColors[size_t(DrawLook::Shadow)], 4, p), p[3] = edge > 1 ? 192 : 128;
        }
    return out;
}

std::string drawLetters(const std::string& text, const DrawFont* font) {
    std::string out;
    char last = 0;
    for (const char c : text) {
        if (c < 32 || c > 126) continue;  // (color codes, and letters that the fonts do not have)
        if (font && last && !digit(c) && !digit(last)) {
            const auto a = font->letters.find(last), b = font->letters.find(c);
            if (a != font->letters.end() && b != font->letters.end()) out.append(size_t(kern(a->second, b->second)), '\x01');
        }
        out += last = c;
    }
    return out;
}
DrawShape drawTextShape(const std::string& letters, const DrawFont& font) {
    const auto each = [&](const auto& put) {
        int x = 0;
        for (const char c : letters) {
            if (c == ' ') x += font.space;
            else if (c == '\x01') x -= x > 0;
            else if (const auto it = font.letters.find(c); it != font.letters.end()) put(x, it->second), x += it->second.width + 1;
        }
        return x;
    };
    DrawShape s;
    s.width = each([](int, const DrawFont::Letter&) {}), s.height = font.line;
    s.level.resize(size_t(s.width) * size_t(s.height));
    each([&](int x, const DrawFont::Letter& l) {
        for (int y = 0; y < l.shape.height; ++y)
            for (int i = 0; i < l.shape.width; ++i)
                if (l.shape.at(i, y)) s.level[size_t(y) * size_t(s.width) + size_t(x + i)] = 1;
    });
    return s;
}

bool drawTextBlock(const std::string& def) { return def == "act.drawtext"; }
bool drawBlock(const std::string& def) { return drawTextBlock(def) || def == "act.drawicon" || def == "act.drawbox" || def == "act.drawbutton"; }

DrawUse drawUse(const TriggerCall& c, const TriggerDef& d, const DrawArt* art, const std::map<std::string, const TriggerNode*>& vars) {
    DrawUse u;
    u.x = std::atoi(value(c, d, "x").c_str()), u.y = std::atoi(value(c, d, "y").c_str());
    const std::string outline = value(c, d, "outline");
    u.picture.outline = outline == "off" ? 0 : outline == "strong" ? 2 : outline == "shadow" ? kDrawShadow : 1;
    const DrawLook look = lookOf(value(c, d, "color"));
    if (c.def == "act.drawbox") {
        u.boxWidth = std::clamp(std::atoi(value(c, d, "w").c_str()), 1, 200), u.boxHeight = std::clamp(std::atoi(value(c, d, "h").c_str()), 1, 100), u.filled = value(c, d, "fill") == "filled";
        u.picture.looks = {look, look, look}, u.picture.shape = boxShape(u.boxWidth, u.boxHeight, u.filled), u.width = u.boxWidth;
        return u;
    }
    u.button = c.def == "act.drawbutton";
    if (!u.button && !drawTextBlock(c.def)) {
        const std::string icon = value(c, d, "icon");
        if (!icon.empty() && icon.size() < 5 && std::all_of(icon.begin(), icon.end(), digit)) u.icon = std::stoi(icon);
        u.picture.looks = {value(c, d, "pixels") == "all" ? DrawLook::Gray : DrawLook::None, look, look == DrawLook::White ? look : DrawLook::White};
        if (!art || u.icon < 0 || size_t(u.icon) >= art->icons.size()) return u;
        u.picture.shape = art->icons[size_t(u.icon)], u.width = u.picture.shape.width;
        // (a dark pixel that is left out is an empty one: the outline can be there)
        if (u.picture.looks[0] == DrawLook::None)
            for (uint8_t& l : u.picture.shape.level) l = l == 1 ? 0 : l;
        return u;
    }
    u.font = std::atoi(value(c, d, "font").c_str());
    const DrawFont* font = art && art->fonts.count(u.font) ? &art->fonts.at(u.font) : nullptr;
    std::string longest;  // (all digits of a number, 32 letters of a text)
    for (const TriggerTextPart& p : triggerTextParts(value(c, d, "text"))) {
        if (p.kind == TriggerTextPart::Kind::Words) {
            u.sample += drawLetters(p.text, font), longest += drawLetters(p.text, font);
            continue;
        }
        u.values = true;
        const auto v = p.kind == TriggerTextPart::Kind::Expression ? vars.find(p.text) : vars.end();
        // (a value from the game is a number, as is an expression that is not a text variable)
        const bool number = p.kind != TriggerTextPart::Kind::NewGameValue && (p.format.empty() || p.format == "m") && (v == vars.end() || v->second->variable.kind != TriggerVariable::Kind::Text);
        u.allLetters = u.allLetters || !number;
        if (p.format != "c") longest += number ? p.format == "m" ? "88888888:88" : "8888888888" : std::string(32, 'W');
        if (p.format != "c") u.sample += number ? p.format == "m" ? "88:88" : "8888" : "Exampletext";
    }
    if (u.button) {
        u.boxWidth = std::clamp(std::atoi(value(c, d, "w").c_str()), 1, 200), u.boxHeight = std::clamp(std::atoi(value(c, d, "h").c_str()), 1, 100), u.width = u.boxWidth;
        const std::string frame = value(c, d, "frame"), key = value(c, d, "key");
        u.frame = frame == "none" ? 0 : frame == "frame" ? 2 : 1;
        u.key = key == "esc" ? char(27) : key.size() == 1 && key[0] >= 'a' && key[0] <= 'z' ? char(key[0] - 32) : char(0);
        const char letter = u.key > 27 ? u.key : char(0);
        const auto other = [](DrawLook l) { return l == DrawLook::White ? DrawLook::Green : DrawLook::White; };
        const DrawLook line = lookOf(value(c, d, "framecolor"));
        const std::string badge = value(c, d, "icon"), at = value(c, d, "iconat");
        if ((at == "left" || at == "top") && !badge.empty() && badge.size() < 5 && std::all_of(badge.begin(), badge.end(), digit)) u.badge = std::stoi(badge), u.badgeTop = at == "top";
        const DrawShape* icon = art && u.badge >= 0 && size_t(u.badge) < art->icons.size() ? &art->icons[size_t(u.badge)] : nullptr;
        const uint8_t bright = look == DrawLook::White ? 1 : 2;  // (an icon in white has one color)
        u.picture.looks = {look, other(look), line}, u.picture.shape = buttonShape(u.boxWidth, u.boxHeight, u.frame, u.sample, font, letter, icon, u.badgeTop, bright);
        u.over = u.picture, u.over.looks[2] = other(line), u.over.shape = buttonShape(u.boxWidth, u.boxHeight, std::max(1, u.frame), u.sample, font, letter, icon, u.badgeTop, bright);
        u.off = u.picture, u.off.looks = {DrawLook::Blue, DrawLook::Blue, DrawLook::Blue}, u.off.shape = buttonShape(u.boxWidth, u.boxHeight, 0, u.sample, font, 0, icon, u.badgeTop, bright);
        return u;
    }
    u.picture.looks = {look, look, look};
    if (font) u.picture.shape = drawTextShape(u.sample, *font), u.width = u.values ? drawTextShape(longest, *font).width : u.picture.shape.width;
    return u;
}

int DrawPlan::drawingOf(const TriggerNode* node) const {
    for (size_t i = 0; i < drawings.size(); ++i)
        if (drawings[i].node == node) return int(i);
    return -1;
}
namespace {
DrawPlan::Bitmap bitmapOf(const DrawUse& u) { return {u.icon, u.boxWidth, u.boxHeight, u.filled, u.picture.looks}; }
DrawPlan::Bitmap badgeBitmap(const DrawUse& u) { return {u.badge, 0, 0, false, {DrawLook::None, DrawLook::White, DrawLook::White}}; }  // (the button gives its colors)
}  // namespace
int DrawPlan::iconOf(const DrawUse& u) const {
    const auto it = std::find(icons.begin(), icons.end(), bitmapOf(u));
    return it == icons.end() ? 0 : int(it - icons.begin());
}
int DrawPlan::badgeOf(const DrawUse& u) const {
    const auto it = u.badge < 0 ? icons.end() : std::find(icons.begin(), icons.end(), badgeBitmap(u));
    return it == icons.end() ? 0 : int(it - icons.begin()) + 1;
}
int DrawPlan::fontOf(int size) const { return fonts.count(size) ? int(std::distance(fonts.begin(), fonts.find(size))) : 0; }
int DrawPlan::needed() const {
    int n = 0;
    for (const int k : need) n += k;
    return n;
}
int DrawPlan::pixels() const {
    int n = 0;
    for (const int k : pool) n += k;
    return n;
}

namespace {
bool plainNumber(const std::string& s) {
    const size_t from = !s.empty() && s[0] == '-' ? 1 : 0;
    return s.size() > from && s.find_first_not_of("0123456789", from) == std::string::npos;
}
// A part of a drawing that stays at its place on the map.
struct PlacedPart {
    int x0, y0, x1, y1, slot, drawing;
    DrawCounts need;
};
// Of each color, the most pixels of the parts that one view can show. A view with the most parts can move right and down until
// a part's end is at its upper left corner, so only those views count.
DrawCounts mostInView(const std::vector<PlacedPart>& parts, int slots, int drawings) {
    constexpr int kWide = kDrawViewWidth + 2 * kDrawViewEdge, kHigh = kDrawViewHeight + 2 * kDrawViewEdge;
    DrawCounts out{};
    std::set<int> lefts;
    for (const PlacedPart& p : parts) lefts.insert(p.x1 - 1);
    std::vector<DrawCounts> own(size_t(drawings), DrawCounts{}), slot(size_t(slots), DrawCounts{});
    for (const int left : lefts) {
        std::vector<const PlacedPart*> column;
        std::set<int> tops;
        for (const PlacedPart& p : parts)
            if (p.x1 > left && p.x0 < left + kWide) column.push_back(&p), tops.insert(p.y1 - 1);
        for (const int top : tops) {
            DrawCounts all{};
            const auto shows = [&](const PlacedPart& p) { return p.y1 > top && p.y0 < top + kHigh; };
            for (const PlacedPart* p : column)
                if (shows(*p))
                    for (size_t i = 0; i < all.size(); ++i) {  // (of a slot, a player sees one drawing)
                        const int n = own[size_t(p->drawing)][i] += p->need[i];
                        int& most = slot[size_t(p->slot)][i];
                        if (n > most) all[i] += n - most, most = n;
                    }
            for (const PlacedPart* p : column)
                if (shows(*p)) own[size_t(p->drawing)] = {}, slot[size_t(p->slot)] = {};
            for (size_t i = 0; i < out.size(); ++i) out[i] = std::max(out[i], all[i]);
        }
    }
    return out;
}
}  // namespace

// The blocks that work with a unit's sprite.
constexpr const char* kSpriteBlocks[] = {"act.unitsurvive", "act.unitcolor", "act.unitpaint", "act.unitgive"};
static bool stayBlock(const std::string& def) { return def == "act.drawstay" || def == "act.drawstayhere"; }
// Every value that the blocks of the triggers have, and the blocks themselves: an element that is in none never changes.
static void blockWords(const std::vector<TriggerNode>& nodes, std::set<std::string>& words) {
    const std::function<void(const std::vector<TriggerCall>&)> list = [&](const std::vector<TriggerCall>& calls) {
        for (const TriggerCall& c : calls) {
            if (!c.enabled) continue;
            words.insert(c.def);
            if (!stayBlock(c.def)) words.insert(c.args.begin(), c.args.end());
            for (const auto& in : c.argBlocks) list(in);
            for (const auto& l : c.lists) list(l);
        }
    };
    for (const TriggerNode& n : nodes) {
        if (!n.enabled) continue;
        words.insert(n.variable.initial), words.insert(n.extra);
        if (!n.isDrawing()) list(n.conditions), list(n.actions), list(n.line);
        blockWords(n.children, words);
    }
}

// A text block with another text, `shift` pixels to the right.
static TriggerCall withText(TriggerCall c, const TriggerDef& d, const std::string& text, int shift) {
    c.args[size_t(d.param("text"))] = text, c.args[size_t(d.param("x"))] = std::to_string(std::atoi(value(c, d, "x").c_str()) + shift);
    return c;
}
// What never changes of a part that no block names, in an element that stays. A text with a value: its words up to the last space before the
// value (no letter of them is nearer to the next one because of it).
static DrawPlan::Still stillOf(const TriggerCall& c, const TriggerDef& d, const DrawArt* art) {
    DrawPlan::Still s;
    if (c.def == "act.drawbutton") return s;
    if (!drawTextBlock(c.def)) return s.all = true, s;
    const std::vector<TriggerTextPart> text = triggerTextParts(value(c, d, "text"));
    if (std::all_of(text.begin(), text.end(), [](const TriggerTextPart& p) { return p.kind == TriggerTextPart::Kind::Words; })) return s.all = true, s;
    const int size = std::atoi(value(c, d, "font").c_str());
    if (text[0].kind != TriggerTextPart::Kind::Words || !art || !art->fonts.count(size)) return s;
    const DrawFont& font = art->fonts.at(size);
    const std::string first = text[0].text, words = first.substr(0, first.rfind(' ') + 1);  // (no space: npos + 1 is 0)
    if (words.find_first_not_of(' ') == std::string::npos) return s;
    const auto width = [&](const std::string& t) { return drawTextShape(drawLetters(t, &font), font).width; };
    s.words = words, s.shift = width(first) - width(first.substr(words.size()));
    return s;
}
// The rest of a text, without the words that never change.
static std::string textAfter(const std::string& text, const std::string& words) {
    std::vector<TriggerTextPart> parts = triggerTextParts(text);
    if (!words.empty()) parts[0].text.erase(0, words.size());
    return triggerTextJoin(parts);
}
static std::string textOf(const std::string& words) { return triggerTextJoin({{TriggerTextPart::Kind::Words, words, -1}}); }

// The elements that a block shows permanently, also in an own block that no trigger uses (its code is made too).
static void stayNames(const std::vector<TriggerNode>& nodes, std::set<std::string>& names) {
    const std::function<void(const std::vector<TriggerCall>&)> list = [&](const std::vector<TriggerCall>& calls) {
        for (const TriggerCall& c : calls) {
            if (!c.enabled) continue;
            if (stayBlock(c.def)) names.insert(value(c, *TriggerDef::find(c.def), "drawing"));
            for (const auto& in : c.argBlocks) list(in);
            for (const auto& l : c.lists) list(l);
        }
    };
    for (const TriggerNode& n : nodes) {
        if (!n.isDrawing()) list(n.conditions), list(n.actions), list(n.line);
        stayNames(n.children, names);
    }
}
// `fixWords` (blockWords): what never changes takes no pixels of the pool.
// The pool gets no more than the map can have: the outlines are left out first.
static void trim(DrawPlan& plan, int budget) {
    const size_t shadow = size_t(DrawLook::Shadow), two = shadow + size_t(kDrawLooks);
    const int letters = plan.pixels() - plan.pool[shadow] - plan.pool[two];
    if (plan.pixels() > budget) {
        plan.pool[shadow] = std::clamp(budget - letters, 0, plan.pool[shadow]);
        plan.pool[two] = std::clamp(budget - letters - plan.pool[shadow], 0, plan.pool[two]);
        if (letters > budget)
            for (size_t i = 0; i < plan.pool.size(); ++i) plan.pool[i] = plan.pool[i] * budget / letters;
    }
    if (const int all = drawImages(plan.pool); all > plan.most)
        for (int& n : plan.pool) n = int(int64_t(n) * plan.most / all);
}
static DrawPlan planOf(const std::vector<TriggerNode>& roots, const DrawArt* art, int budget, const std::map<std::string, const TriggerNode*>& vars, const std::set<std::string>* fixWords, std::vector<PlacedPart>* fixedParts, bool pairs = false) {
    DrawPlan plan;
    using Counts = DrawCounts;
    const auto add = [](Counts& a, const Counts& b) { for (size_t i = 0; i < a.size(); ++i) a[i] += b[i]; };
    const auto most = [](Counts& a, const Counts& b) { for (size_t i = 0; i < a.size(); ++i) a[i] = std::max(a[i], b[i]); };
    std::vector<Counts> over;  // of each slot: what the button under the mouse needs more
    std::set<std::string> shows, moved, stay;  // (stay: a block shows it permanently)
    // (moved: a block shows it somewhere else than at its own place)
    std::vector<PlacedPart> placed;
    // An own block runs with the texts of each use in the places of its text parameters (as the generator's copies of it).
    std::map<std::string, const TriggerNode*> blocks;
    const std::function<void(const TriggerNode&)> own = [&](const TriggerNode& n) {
        if (n.kind == TriggerNode::Kind::Trigger) blocks.emplace(TriggerDef::kOwnPrefix + n.name, &n);
        for (const TriggerNode& c : n.children) own(c);
    };
    if (!roots.empty()) own(roots[0]);
    using Words = std::map<std::string, std::string>;  // (the text parameters of the block, and what the use gives them)
    std::set<std::pair<const TriggerNode*, Words>> seen;
    std::set<const TriggerNode*> open;  // (a block that uses itself is an error of its own)
    Words words;
    const auto withWords = [&](std::string text) {
        std::vector<TriggerTextPart> parts = triggerTextParts(text);
        bool found = false;
        for (TriggerTextPart& p : parts)
            if (const auto it = p.kind == TriggerTextPart::Kind::Expression ? words.find(p.text) : words.end(); it != words.end()) p = {TriggerTextPart::Kind::Words, it->second, -1}, found = true;
        return found ? triggerTextJoin(parts) : text;
    };
    const std::function<void(const std::vector<TriggerCall>&)> list = [&](const std::vector<TriggerCall>& calls) {
        for (const TriggerCall& c : calls) {
            if (const auto at = c.enabled ? blocks.find(c.def) : blocks.end(); at != blocks.end()) {
                const TriggerNode& block = *at->second;
                Words use;
                for (size_t i = 0; i < block.params.size(); ++i)
                    if (TriggerSet::paramType(block.params[i]) == "Text") use[block.params[i].name] = withWords(i < c.args.size() ? c.args[i] : block.params[i].variable.initial);
                if (block.enabled && !use.empty() && !open.count(&block) && seen.emplace(&block, use).second) {
                    open.insert(&block);
                    std::swap(words, use);
                    list(block.conditions), list(block.actions);
                    std::swap(words, use);
                    open.erase(&block);
                }
            }
            if (c.enabled) for (const auto& in : c.argBlocks) list(in);
            const TriggerDef* d = c.enabled ? TriggerDef::find(c.def) : nullptr;
            if (!d) continue;
            if (c.def == "act.drawshow" || c.def == "act.drawshowat" || c.def == "act.drawshowhere") shows.insert(value(c, *d, "drawing"));
            if (c.def == "act.drawshow" || c.def == "act.drawshowat") moved.insert(value(c, *d, "drawing"));
            if (c.def == "act.drawturn" && value(c, *d, "state") == "off") plan.turned.insert(value(c, *d, "button"));
            if (c.def == "act.drawsettext") plan.says[value(c, *d, "label")].push_back(withWords(value(c, *d, "text")));
            for (const auto& l : c.lists) list(l);
        }
    };
    const std::function<void(const TriggerNode&)> walk = [&](const TriggerNode& n) {
        if (!n.enabled) return;
        const bool texts = std::any_of(n.params.begin(), n.params.end(), [](const TriggerNode& p) { return TriggerSet::paramType(p) == "Text"; });
        if (!n.isDrawing() && !texts) list(n.conditions), list(n.actions);  // (a block with text parameters: at its uses)
        for (const TriggerNode& c : n.children) walk(c);
    };
    for (const TriggerNode& r : roots) walk(r);
    if (fixWords) stayNames(roots, stay);
    std::map<std::string, int> slots;
    const std::function<void(const TriggerNode&)> find = [&](const TriggerNode& n) {
        for (const TriggerNode& c : n.children) find(c);
        if (!n.isDrawing()) return;
        DrawPlan::Drawing g;
        g.node = &n, g.first = plan.parts(), g.shown = shows.count(n.name) != 0 || (n.variable.place.on && (n.variable.place.atStart || n.variable.place.location));
        g.stays = fixWords && stay.count(n.name), g.live = g.shown || !g.stays, g.shown |= g.stays;
        const auto [at, fresh] = n.variable.slot.empty() ? std::pair{slots.end(), true} : slots.emplace(n.variable.slot, plan.slots);
        g.slot = fresh ? plan.slots++ : at->second;
        if (fresh) plan.slotNeed.push_back({}), over.push_back({}), plan.slotOnMap.push_back(true);
        const ElementPlace& place = n.variable.place;
        // (a part with a variable as its X or Y can be anywhere)
        const bool stays = place.on && !place.screen && !moved.count(n.name) && std::all_of(n.actions.begin(), n.actions.end(), [](const TriggerCall& c) {
            const TriggerDef* d = c.enabled && drawBlock(c.def) ? TriggerDef::find(c.def) : nullptr;
            return !d || (plainNumber(value(c, *d, "x")) && plainNumber(value(c, *d, "y")));
        });
        if (!stays) plan.slotOnMap[size_t(g.slot)] = false;
        const bool remains = fixWords && stays && place.atStart && !place.location && n.variable.slot.empty() && !fixWords->count(n.name);
        g.fixed = remains;
        Counts all{}, hover{}, fixed{};
        const auto resources = [&](const DrawUse& u) {  // what the map needs to draw it
            plan.buttons |= u.button;
            if (u.key) plan.keys.insert(u.key);
            if (u.badge >= 0 && std::find(plan.icons.begin(), plan.icons.end(), badgeBitmap(u)) == plan.icons.end()) plan.icons.push_back(badgeBitmap(u));
            if (!u.font) {
                if (std::find(plan.icons.begin(), plan.icons.end(), bitmapOf(u)) == plan.icons.end()) plan.icons.push_back(bitmapOf(u));
            } else {
                std::set<char>& letters = plan.fonts[u.font];
                for (const char ch : u.sample) letters.insert(ch);
                if (u.values) for (const char ch : std::string("0123456789-")) letters.insert(ch);
                if (u.allLetters) for (char ch = 33; ch < 127; ++ch) letters.insert(ch);
            }
            plan.cells = std::max(plan.cells, (u.width + 2) * (u.picture.shape.height + 2));
        };
        std::vector<std::array<int, 4>> boxes;
        for (const TriggerCall& c : n.actions) {
            const TriggerDef* d = c.enabled && drawBlock(c.def) ? TriggerDef::find(c.def) : nullptr;
            if (!d) continue;
            const std::string name = d->param("name") < 0 ? std::string() : value(c, *d, "name"), part = n.name + "/" + name;
            if (!name.empty()) plan.partOf.emplace(part, g.first + g.parts);
            ++g.parts;
            const DrawPlan::Still still = remains && (name.empty() || !fixWords->count(part)) ? stillOf(c, *d, art) : DrawPlan::Still{};
            plan.still.push_back(still), plan.single.push_back(true);
            if (g.stays && c.def != "act.drawbutton") {
                const DrawUse u = drawUse(c, *d, art, vars);
                resources(u);
                const std::array<int, 4> box{u.x, u.y, u.x + std::max(u.width, u.picture.shape.width) + 2, u.y + u.picture.shape.height + 2};
                for (const auto& b : boxes) g.covers |= box[0] < b[2] && b[0] < box[2] && box[1] < b[3] && b[1] < box[3];
                boxes.push_back(box);
                g.stayWidth = std::max(g.stayWidth, box[2]), g.stayHeight = std::max(g.stayHeight, box[3]);
                if (!g.live) g.width = std::max(g.width, u.x + u.picture.shape.width + 2), g.height = std::max(g.height, box[3]);
            }
            if (!g.live && c.def != "act.drawbutton") {
                if (const auto s = name.empty() ? plan.says.end() : plan.says.find(part); s != plan.says.end())
                    for (const std::string& text : s->second) {
                        TriggerCall other = c;
                        other.args[size_t(d->param("text"))] = text;
                        resources(drawUse(other, *d, art, vars));
                    }
                g.pixels += drawUse(c, *d, art, vars).picture.pixels();
                continue;
            }
            if (still.all || !still.words.empty()) {  // (Build works these pixels out: the map needs no letters or icons for them)
                const DrawUse u = drawUse(still.all ? c : withText(c, *d, textOf(still.words), 0), *d, art, vars);
                g.width = std::max(g.width, u.x + u.picture.shape.width + 2), g.height = std::max(g.height, u.y + u.picture.shape.height + 2);
                const Counts need = u.picture.count();
                add(fixed, need);
                fixedParts->push_back({place.x + u.x, place.y + u.y, place.x + u.x + u.picture.shape.width + 2, place.y + u.y + u.picture.shape.height + 2, 0, 0, need});
                if (still.all) continue;
            }
            g.fixed = false;
            // The part as it is, and with each text that a trigger gives it: the most of each color.
            std::vector<DrawUse> uses{drawUse(still.words.empty() ? c : withText(c, *d, textAfter(value(c, *d, "text"), still.words), still.shift), *d, art, vars)};
            if (const auto s = name.empty() ? plan.says.end() : plan.says.find(part); s != plan.says.end())
                for (const std::string& text : s->second) {
                    TriggerCall other = c;
                    other.args[size_t(d->param("text"))] = text;
                    uses.push_back(drawUse(other, *d, art, vars));
                }
            const bool two = pairs && std::none_of(uses.begin(), uses.end(), [](const DrawUse& u) { return u.values; });
            plan.single.back() = !two;
            Counts need{};
            PlacedPart at{INT_MAX, INT_MAX, INT_MIN, INT_MIN, g.slot, int(plan.drawings.size()), {}};
            for (const DrawUse& u : uses) {
                resources(u);
                g.width = std::max(g.width, u.x + u.picture.shape.width + 2), g.height = std::max(g.height, u.y + u.picture.shape.height + 2);  // (with room for the outline)
                at.x0 = std::min(at.x0, place.x + u.x), at.y0 = std::min(at.y0, place.y + u.y);
                at.x1 = std::max(at.x1, place.x + u.x + std::max(u.width, u.picture.shape.width) + 2), at.y1 = std::max(at.y1, place.y + u.y + u.picture.shape.height + 2);
                const Counts as = u.picture.count(two);
                most(need, as);
                if (u.button) {  // (one button at a time is under the mouse; a button that is off is dark blue, with no frame)
                    const Counts is = u.over.count(two);
                    for (size_t i = 0; i < hover.size(); ++i) hover[i] = std::max(hover[i], is[i] - as[i]);
                    if (plan.turned.count(part)) most(need, u.off.count(two));
                }
            }
            add(all, need);
            if (stays) at.need = need, placed.push_back(at);
        }
        const int never = std::accumulate(fixed.begin(), fixed.end(), 0);
        plan.fixed += never, g.pixels += never + drawImages(all), g.name = n.name;
        most(plan.slotNeed[size_t(g.slot)], all), most(over[size_t(g.slot)], hover);
        plan.drawings.push_back(g);
    };
    for (const TriggerNode& r : roots) find(r);
    Counts hover{};
    for (size_t i = 0; i < plan.slotNeed.size(); ++i) most(hover, over[i]);
    for (size_t i = 0; i < plan.slotNeed.size(); ++i) if (!plan.slotOnMap[i]) add(plan.need, plan.slotNeed[i]);
    std::erase_if(placed, [&](const PlacedPart& p) { return !plan.slotOnMap[size_t(p.slot)]; });
    plan.mapNeed = mostInView(placed, plan.slots, int(plan.drawings.size()));
    add(plan.need, plan.mapNeed);
    add(plan.need, hover);  // (the mouse is on one button of the screen)
    plan.pool = plan.need, plan.pairs = pairs;
    trim(plan, budget);
    return plan;
}

DrawPlan drawPlan(const std::vector<TriggerNode>& roots, const DrawArt* art, int budget, const std::map<std::string, const TriggerNode*>& vars) { return planOf(roots, art, budget, vars, nullptr, nullptr); }

DrawPlan mapDrawPlan(const TriggerSet& set, const DrawArt* art, int budget, int pictureDots, int units, bool option, bool scripts) {
    const auto vars = set.variables();
    DrawPlan plan = planOf(set.roots, art, budget, vars, nullptr, nullptr);
    std::set<std::string> words;
    blockWords(set.roots, words);
    if (plan.empty() && set.picturePlaces.empty() && !words.count("act.pictureshow") && !words.count("act.picturehide")) return plan;  // (no pixels)
    const int sprites = plan.needed() + units + pictureDots;
    // Too many for one pixel in each sprite: two where one is right over the other. What the pictures have is not for them.
    const int most = std::clamp(kDrawImages - pictureDots - 3 * units, std::min(budget, kDrawInView), kDrawInView);
    // `seen`: the fixed pixels that one view can show. With them, it can have no more than StarCraft can show.
    const auto paired = [&](const std::set<std::string>* fixWords, int seen) {
        const int room = std::min(most, kDrawInView - seen);
        if (plan.needed() + pictureDots <= budget || room <= budget) return;
        std::vector<PlacedPart> again;
        plan = planOf(set.roots, art, budget, vars, fixWords, &again, true);
        plan.most = room;
        trim(plan, budget);
    };
    // (With sprites of their own, a loop over units passes over one that a hit kills: Survive deadly hit would miss it. And no trigger can
    // change a unit's color, which is in its sprite.)
    const bool needs = std::any_of(std::begin(kSpriteBlocks), std::end(kSpriteBlocks), [&](const char* b) { return words.count(b) != 0; }) ||
                       std::any_of(words.begin(), words.end(), [](const std::string& w) { return w.find("sprite") != std::string::npos || w.find("set_color") != std::string::npos || w.find("cgive") != std::string::npos; });
    std::set<std::string> permanent;
    stayNames(set.roots, permanent);
    const bool stays = !permanent.empty();
    if (!option && !stays && (sprites <= kEffectSprites / 2 || needs || scripts)) return paired(nullptr, 0), plan;
    std::vector<PlacedPart> parts;
    plan = planOf(set.roots, art, budget, vars, &words, &parts);
    if (stays) plan.stay = std::max(1, kDrawFixed - plan.fixed), plan.spritesForced = (needs || scripts) && !option;
    // (all show, so each has a slot of its own, and its pixels count together)
    for (size_t i = 0; i < parts.size(); ++i) {
        PlacedPart& p = parts[i];
        p.slot = p.drawing = int(i), p.need = {std::accumulate(p.need.begin(), p.need.end(), 0)};
    }
    const int seen = mostInView(parts, int(parts.size()), int(parts.size()))[0], stay = plan.stay;
    const bool forced = plan.spritesForced;
    if (!stays) paired(&words, seen);  // (else the pixels of the pool would leave no room in a view for the ones that a block adds)
    plan.more = true, plan.fixedInView = seen, plan.stay = stay, plan.spritesForced = forced;
    return plan;
}

std::vector<EffectPictureFixed> drawFixed(const DrawPlan& plan, const DrawArt& art, const std::map<std::string, const TriggerNode*>& vars) {
    // Of two pixels at one place, only the one of the later part stays, as on the page (drawingRgba): the game gives these sprites no order.
    std::vector<std::pair<const TriggerCall*, std::pair<const DrawPlan::Drawing*, const DrawPlan::Still*>>> parts;
    std::vector<EffectPictureFixed> lit, edge;
    std::set<std::pair<int, int>> taken;
    for (const DrawPlan::Drawing& g : plan.drawings) {
        size_t number = size_t(g.first);
        for (const TriggerCall& c : g.node->actions)
            if (c.enabled && drawBlock(c.def) && TriggerDef::find(c.def)) parts.push_back({&c, {&g, &plan.still[number++]}});
    }
    for (size_t k = parts.size(); k-- > 0;) {
        const TriggerCall& c = *parts[k].first;
        const ElementPlace& place = parts[k].second.first->node->variable.place;
        const DrawPlan::Still& still = *parts[k].second.second;
        if (still.all || !still.words.empty()) {
            const TriggerDef* d = TriggerDef::find(c.def);
            const DrawUse u = drawUse(still.all ? c : withText(c, *d, textOf(still.words), 0), *d, &art, vars);
            const DrawShape& s = u.picture.shape;
            const auto put = [&](std::vector<EffectPictureFixed>& to, int x, int y, DrawLook look) {
                if (&to == &lit && !taken.emplace(place.x + u.x + x, place.y + u.y + y).second) return;
                to.push_back({{uint16_t(kPixelImage), uint8_t(kPixelFrame), kLookDraw[size_t(look)], -1, false}, place.x + u.x + 1 + x, place.y + u.y + 1 + y - kPixelDrop});  // (+ 1: the room for the outline, as sd_dwMake)
            };
            for (int y = -1; y <= s.height; ++y)
                for (int x = -1; x <= s.width; ++x) {
                    const int l = s.at(x, y);
                    if (l && u.picture.looks[size_t(l - 1)] != DrawLook::None) put(lit, x, y, u.picture.looks[size_t(l - 1)]);
                    else for (int i = edgeAt(s, x, y, u.picture.outline); i > 0; --i) put(edge, x, y, DrawLook::Shadow);
                }
        }
    }
    std::erase_if(edge, [&](const EffectPictureFixed& f) { return taken.count({f.x - 1, f.y - 1 + kPixelDrop}) != 0; });
    lit.insert(lit.end(), edge.begin(), edge.end());  // (the outlines are behind all parts)
    return lit;
}

std::vector<uint8_t> drawingRgba(const TriggerNode& drawing, const DrawArt* art, const std::map<std::string, const TriggerNode*>& vars, int& width, int& height, int& pixels, DrawButtons buttons,
                                 int over) {
    struct Part {
        std::vector<uint8_t> px;
        int x, y, w, h;
    };
    std::vector<Part> parts;
    width = height = pixels = 0;
    for (const TriggerCall& c : drawing.actions) {
        const TriggerDef* d = c.enabled && drawBlock(c.def) ? TriggerDef::find(c.def) : nullptr;
        if (!d) continue;
        const DrawUse u = drawUse(c, *d, art, vars);
        const DrawPicture& picture = !u.button ? u.picture : buttons == DrawButtons::Off ? u.off : buttons == DrawButtons::Over || &c - drawing.actions.data() == over ? u.over : u.picture;
        if (picture.shape.level.empty()) continue;
        Part p{{}, std::clamp(u.x, 0, 1000), std::clamp(u.y, 0, 600), 0, 0};
        p.px = picture.rgba(p.w, p.h);
        width = std::max(width, p.x + p.w), height = std::max(height, p.y + p.h), pixels += picture.pixels();
        parts.push_back(std::move(p));
    }
    std::vector<uint8_t> out(size_t(width) * size_t(height) * 4);
    for (const bool letters : {false, true})  // (the outlines are behind all parts)
        for (const Part& p : parts)
            for (int y = 0; y < p.h; ++y)
                for (int x = 0; x < p.w; ++x) {
                    const uint8_t* from = &p.px[size_t(y * p.w + x) * 4];
                    if (from[3] && (from[3] == 255) == letters) std::copy(from, from + 4, &out[(size_t(p.y + y) * size_t(width) + size_t(p.x + x)) * 4]);
                }
    return out;
}

std::vector<EffectPictureDot> drawPool(const DrawPlan& plan) {
    std::vector<EffectPictureDot> out;
    if (plan.pixels() == 0 && !plan.empty()) return {{uint16_t(kPixelImage), uint8_t(kPixelFrame), kLookDraw[0], -1, false}};  // (no block shows a drawing: the code has at least one pixel)
    for (const size_t i : kPoolOrder) {
        EffectPictureDot d{uint16_t(kPixelImage), uint8_t(kPixelFrame), kLookDraw[i < 10 ? i % 5 : i - 10], -1, false};
        if (plan.pairs) d.frame = kPairFrame;
        if (i >= size_t(kDrawLooks)) d.below = i < 10 ? d.look : kLookDraw[size_t(DrawLook::Shadow)];
        out.insert(out.end(), size_t(plan.pool[i]), d);
    }
    return out;
}

std::string drawCode(const DrawPlan& plan, const DrawArt& art, bool errors) {
    Bits bits;
    std::vector<uint32_t> iconAt, iconLooks, glyph, line, space, pool, poolEnd;
    for (const DrawPlan::Bitmap& m : plan.icons) {
        const auto& looks = m.looks;
        iconAt.push_back(uint32_t(bits.align()));
        uint32_t code = 0;
        for (size_t i = 0; i < looks.size(); ++i) code |= (looks[i] == DrawLook::None ? 15u : uint32_t(looks[i])) << (4 * (i + 1));
        iconLooks.push_back(code);
        static const DrawShape none{1, 1, {0}};
        const DrawShape box = m.width ? boxShape(m.width, m.height, m.filled) : DrawShape{};
        const DrawShape& s = m.width ? box : m.icon >= 0 && size_t(m.icon) < art.icons.size() && !art.icons[size_t(m.icon)].level.empty() ? art.icons[size_t(m.icon)] : none;
        const auto level = [&](size_t i) { return uint32_t(s.level[i] && looks[size_t(s.level[i] - 1)] == DrawLook::None ? 0 : s.level[i]); };
        bits.put(uint32_t(s.width), 8), bits.put(uint32_t(s.height), 8), bits.put(level(0), 2);
        for (size_t i = 0; i < s.level.size();) {
            size_t j = i;
            while (j < s.level.size() && level(j) == level(i)) ++j;
            bits.run(uint32_t(j - i));
            if (j < s.level.size()) {
                const uint32_t step = (level(j) - level(i)) & 3;
                if (step == 1) bits.put(0, 1);
                else bits.put(1, 1), bits.put(step - 2, 1);
            }
            i = j;
        }
    }
    for (const auto& [size, used] : plan.fonts) {
        static const DrawFont none;
        const DrawFont& f = art.fonts.count(size) ? art.fonts.at(size) : none;
        line.push_back(uint32_t(f.line)), space.push_back(uint32_t(f.space));
        for (int ch = 32; ch < 127; ++ch) {
            const auto it = used.count(char(ch)) ? f.letters.find(char(ch)) : f.letters.end();
            if (it == f.letters.end()) {
                glyph.push_back(0);
                continue;
            }
            const DrawShape& s = it->second.shape;
            int top = 0, x0 = s.width;
            const auto blank = [&](int y) { for (int x = 0; x < s.width; ++x) if (s.at(x, y)) return false; return true; };
            while (blank(top)) ++top;
            int end = s.height;
            while (blank(end - 1)) --end;
            x0 = 0;
            glyph.push_back(uint32_t(bits.align()) + 1);
            bits.put(uint32_t(it->second.width), 5), bits.put(uint32_t(end - top), 5), bits.put(uint32_t(x0), 5), bits.put(uint32_t(top), 5);
            for (int y = top; y < end; ++y)
                for (int x = 0; x < s.width; ++x) bits.put(s.at(x, y) != 0, 1);
        }
    }
    const size_t kinds = size_t(plan.pairs ? kDrawKinds : kDrawLooks);
    pool.resize(kinds), poolEnd.resize(kinds);
    uint32_t dots = 0;
    for (const size_t i : kPoolOrder) if (i < kinds) pool[i] = dots, poolEnd[i] = dots += uint32_t(plan.pool[i]);
    const std::string L = std::to_string(kinds);
    const std::string N = std::to_string(std::max(1, plan.pixels())), K = std::to_string(std::max(1, plan.parts())), D = std::to_string(std::max<size_t>(1, plan.drawings.size())), C = std::to_string(std::max(16, plan.cells));
    std::string error, room;
    if (errors) {
        error = "    if (sd_dwGot < sd_dwNeed) {\n        const cp = getcurpl();\n        setcurpl(getuserplayerid());\n"
                "        sd_dwSay.printAt(9, \"\\x06Element \", ptr2s(sd_dwNames[s]), \": \", sd_dwNeed, \" sprites needed, \", sd_dwGot, \" free\");\n        setcurpl(cp);\n    }\n";
        room = "if (sd_pictures.sd_pcAgain >= 500) { const cp = getcurpl(); setcurpl(getuserplayerid()); sd_dwSay.printAt(9, \"\\x06Elements: the game has no room for all pixels\"); setcurpl(cp); }";
    }
    // Show an element permanently: the same parts, but their pixels become fixed ones (sd_pcStayDot), on all computers.
    std::string stayVars, stayCode;
    if (plan.stay) {
        int cells = 0;
        for (const DrawPlan::Drawing& g : plan.drawings) if (g.stays && g.covers) cells = std::max(cells, g.stayWidth * g.stayHeight);
        std::vector<uint32_t> looks;
        for (int i = 0; i < kDrawLooks; ++i) looks.push_back(uint32_t(kPixelImage | kPixelFrame << 10 | kLookDraw[i] << 18));
        stayVars = "var sd_dwStay = 0;  // not 0: the parts become fixed pixels; 1: all, 2: those that are not an outline, 3: the outlines\nvar sd_dwStayX = 0; var sd_dwStayY = 0;\n"
                   "const sd_dwStayAt = EUDArray(4096); const sd_dwStayOf = EUDArray(4096); var sd_dwStays = 0; var sd_dwStaySlot = 0;  // the places that have a drawing, and which one\n"
                   "const sd_dwStayNo = EUDArray(" + D + ");  // the last place that had no room for each drawing\nconst sd_dwStayLook = " + array(looks) + ";  // (as sd_pcDot)\n" +
                   (cells ? "const sd_dwTaken = EUDArray(" + std::to_string(cells) + "); var sd_dwTakes = 0; var sd_dwTakeW = 0; var sd_dwTakeH = 0;  // the pixels of the drawing that a part has: the game gives fixed ones no order\n" : "") +
                   "function sd_dwStayDot(look, x, y) {\n    const mx = sd_dwStayX + x; const my = sd_dwStayY + y;\n" +
                   (cells ? "    if (sd_dwStay != 1) {\n        if (look == 4) { if (sd_dwStay == 2) return; } else if (sd_dwStay == 3) { return; }\n"
                            "        const cx = mx - sd_dwBx; const cy = my - sd_dwBy;\n        if (cx < sd_dwTakeW && cy < sd_dwTakeH) {\n            const i = cy * sd_dwTakeW + cx;\n"
                            "            const by = sd_dwTaken[i]; if (by == sd_dwTakes) return;\n            if (look != 4) sd_dwTaken[i] = sd_dwTakes;\n        }\n    }\n" : "") +
                   "    sd_pictures.sd_pcStayDot(sd_dwStayLook[look], mx, my - " + std::to_string(kPixelDrop) + ");\n}\n";
        stayCode = "// A drawing that stays until the game ends: its parts come between these. `place` 0: its corner is at x, y; 1: its middle is at the\n// location x. `w` 0: a drawing with one part. `tw`, `th`: not 0 when a part is over another one.\n"
                   "function sd_drawStay(d, place, x, y, w, h, tw, th) {\n    var bx = x; var by = y;\n    if (place == 1) {\n        const l = EPD(0x58DC60) + 5 * (x - 1);\n"
                   "        bx = (dwread_epd(l) + dwread_epd(l + 2)) / 2 - w / 2; by = (dwread_epd(l + 1) + dwread_epd(l + 3)) / 2 - h / 2;\n    }\n"
                   "    const key = bx + by * 65536 + 1;\n    const no = sd_dwStayNo[d]; if (no == key) return 0;\n"
                   "    var i = (bx + by * 7 + d * 61) & 4095;\n    while (sd_dwStayAt[i] != 0) {\n        if (sd_dwStayAt[i] == key && sd_dwStayOf[i] == d) return 0;  // (it is there already)\n        i = (i + 1) & 4095;\n    }\n"
                   "    if (sd_dwStays >= 3500) return 0;\n    sd_dwStays += 1; sd_dwStayAt[i] = key; sd_dwStayOf[i] = d; sd_dwStaySlot = i;\n"
                   "    sd_dwStay = 1; sd_dwHere = 1; sd_dwMode = 3; sd_dwBx = bx; sd_dwBy = by;\n    if (place == 1 && w == 0) sd_dwMode = 1;\n" +
                   std::string(cells ? "    if (tw > 0) { sd_dwStay = 2; sd_dwTakes += 1; sd_dwTakeW = tw; sd_dwTakeH = th; }\n" : "") +
                   "    sd_pictures.sd_pcStayBegin();\n    return 1;\n}\nfunction sd_drawStayEdge() { sd_dwStay = 3; }\n"
                   "function sd_drawStayDone(w, h, others) {  // `others`: the sprites of the effects\n    sd_dwStay = 0; sd_dwHere = 0;\n    const made = sd_pictures.sd_pcStayEnd(sd_dwBx + w / 2, sd_dwBy + h / 2, others);\n"
                   "    if (made == 0) {\n        const i = sd_dwStaySlot; sd_dwStayNo[sd_dwStayOf[i]] = sd_dwStayAt[i];\n        sd_dwStayAt[i] = 0; sd_dwStays -= 1;\n" +
                   (errors ? "        const cp = getcurpl(); setcurpl(getuserplayerid()); sd_dwSay.printAt(9, \"\\x06Elements: no room for more permanent pixels\"); setcurpl(cp);\n" : "") + "    }\n}\n";
    }
    std::string c = "// Generated by StarDraft from the drawings of the Elements tab. Do not edit: it is rewritten on every build.\n"
                    "// The pixels are the first dots of sdpictures.eps. Each computer uses them for the drawings of its own player.\n"
                    "import .sdpictures as sd_pictures;\n"
                    "// The icons (width, height, then runs of a level) and the letters (width, height, place, then a bit for each pixel)\n"
                    "const sd_dwData = " + array(bits.words) + ";\n"
                    "const sd_dwIconAt = " + array(iconAt) + ";\nconst sd_dwIconLooks = " + array(iconLooks) + ";  // the color of each level, 4 bits each\n"
                    "const sd_dwGlyph = " + array(glyph) + ";\nconst sd_dwLine = " + array(line) + ";\nconst sd_dwSpace = " + array(space) + ";\n"
                    "const sd_dwPool = " + array(pool) + "; const sd_dwPoolEnd = " + array(poolEnd) + ";  // the pixels of each color: white, gray, green, blue, shadow" + (plan.pairs ? "; then two in one sprite: of one color, and with a shadow below" : "") + "\n";
    if (errors) {
        // (a message that one computer writes for its own player. eudplib's error line must come on all computers in the same frame.)
        c += "const sd_dwSay = StringBuffer(1023);\nconst sd_dwNames = EUDArray(list(";
        bool any = false;
        for (const DrawPlan::Drawing& g : plan.drawings)
            for (int i = 0; i < g.parts; ++i) c += (std::exchange(any, true) ? ", " : "") + std::string("Db(") + quote(g.node->name) + ")";
        if (!any) c += "0";
        c += "));\n";
    }
    if (plan.pairs) c += "const sd_dwSingle = " + array(std::vector<uint32_t>(plan.single.begin(), plan.single.end())) + ";  // of each part: 1 when it has a value, and takes no sprites with two pixels (Build does not know which it needs)\n";
    const std::vector<uint32_t> keys(plan.keys.begin(), plan.keys.end());
    c += "const sd_dwKeys = " + array(keys) + "; const sd_dwKeyCount = " + std::to_string(keys.size()) + ";  // the hotkeys of the buttons\n";
    std::vector<uint32_t> first, slot, owner;
    for (size_t i = 0; i < plan.drawings.size(); ++i) {
        const DrawPlan::Drawing& g = plan.drawings[i];
        first.push_back(uint32_t(g.first)), slot.push_back(uint32_t(g.slot));
        owner.insert(owner.end(), size_t(g.parts), uint32_t(i));
    }
    first.push_back(uint32_t(plan.parts()));
    if (owner.empty()) owner.push_back(0);
    c += "const sd_dwFirst = " + array(first) + ";  // each drawing's first part\n"
         "const sd_dwSlot = " + array(slot) + "; const sd_dwDrawings = " + std::to_string(slot.size()) + ";  // a player sees one drawing of a slot at a time\n"
         "const sd_dwOwner = " + array(owner) + ";  // the drawing of each part\n"
         "const sd_dwOff = EUDArray(8 * " + K + ");  // for each player and part: 1 for a button that a trigger turned off\n"
         "const sd_dwClick = EUDArray(8);  // the button that each player clicked, in this trigger cycle (from 1; the same on all computers)\n"
         "const sd_dwIsSaid = EUDArray(8 * " + std::to_string(std::max<size_t>(1, plan.says.size())) + "); const sd_dwSaid = Db(" + std::to_string(8 * kDrawSaid * std::max<size_t>(1, plan.says.size())) + ");  // the texts that triggers gave the labels\n";
    c += "const sd_dwOpen = EUDArray(8 * " + D + ");  // for each player and drawing: 0 hidden, 1 at a location, 2 on the screen (the same on all computers)\n"
         "const sd_dwOpenX = EUDArray(8 * " + D + "); const sd_dwOpenY = EUDArray(8 * " + D + ");\n"
         "var sd_dwHere = 0; var sd_dwVx = 0; var sd_dwVy = 0; var sd_dwMode = 0; var sd_dwBx = 0; var sd_dwBy = 0;  // of the drawing that sd_drawOpen found: whether this computer shows it, the view, and its place\n";
    c += R"SD(const sd_dwNext = EUDArray()SD" + N + R"SD();   // the next dot of the same list: free ones of a look, or a drawing's
const sd_dwX = EUDArray()SD" + N + R"SD();
const sd_dwY = EUDArray()SD" + N + R"SD();
const sd_dwLook = EUDArray()SD" + N + R"SD();
const sd_dwShown = EUDArray()SD" + N + R"SD();  // 0: it waits, 1: it shows, 2: its drawing has it, past the map's edge
const sd_dwFree = EUDArray()SD" + L + R"SD();
const sd_dwHead = EUDArray()SD" + K + R"SD();
const sd_dwPlace = EUDArray()SD" + K + R"SD();  // 0: none, 1: its middle at a place of the map, 2: on the screen, 3: its corner at a place of the map
const sd_dwPx = EUDArray()SD" + K + R"SD(); const sd_dwPy = EUDArray()SD" + K + R"SD();
const sd_dwLx = EUDArray()SD" + K + R"SD(); const sd_dwLy = EUDArray()SD" + K + R"SD();
const sd_dwNew = EUDArray()SD" + K + R"SD(); const sd_dwKey = EUDArray()SD" + K + R"SD();
const sd_dwShort = EUDArray()SD" + K + R"SD();  // not 0: it had too few dots, when sd_dwGive was 1 less
const sd_dwWide = EUDArray()SD" + K + R"SD(); const sd_dwHigh = EUDArray()SD" + K + R"SD();
const sd_dwMask = EUDArray()SD" + C + R"SD();
)SD" + stayVars + R"SD(var sd_dwHang = 0;  // the free dots that still show
var sd_dwGive = 0; var sd_dwBack = 0;  // how many times dots came back for other drawings; the dots of the last sd_dwClear
var sd_dwStarted = 0; var sd_dwNeed = 0; var sd_dwGot = 0; var sd_dwDirty = 0; var sd_dwAll = 0;
var sd_dwSized = 0; var sd_dwTyped = 0; var sd_dwOx = 0; var sd_dwOy = 0; var sd_dwStepX = 0; var sd_dwStepY = 0;
var sd_dwAt = 0; var sd_dwWord = 0; var sd_dwLeft = 0;
var sd_dwHeld = 0; var sd_dwPress = 0; var sd_dwPicked = 0;  // this computer only: the mouse button, the button that it clicked
var sd_dwFound = 0; var sd_dwOver = 0;  // this computer only: whether this frame has a button under the mouse, and the part that had it last (from 1)
const sd_dwKeyIs = EUDArray(128);  // this computer only, each hotkey: 0 up, 1 down, 2 pressed in this frame
function sd_dwBit() {
    if (sd_dwLeft == 0) { sd_dwWord = sd_dwData[sd_dwAt]; sd_dwAt += 1; sd_dwLeft = 32; }
    const b = sd_dwWord & 1;
    sd_dwWord = sd_dwWord >> 1; sd_dwLeft -= 1;
    return b;
}
function sd_dwBits(n) {
    var v = 0; var m = 1;
    while (n > 0) { const b = sd_dwBit(); if (b == 1) v += m; m += m; n -= 1; }
    return v;
}
function sd_dwRun() {
    var n = 0; var b = sd_dwBit();
    while (b == 0) { n += 1; b = sd_dwBit(); }
    var v = 1;
    while (n > 0) { v += v; const c = sd_dwBit(); v += c; n -= 1; }
    return v;
}
function sd_dwStart() {
    sd_dwStarted = 1;
    for (var l = 0; l < )SD" + L + R"SD(; l++) {
        const end = sd_dwPoolEnd[l];
        sd_dwFree[l] = end;  // (d + 1 in a list, 0 ends it)
        const begin = sd_dwPool[l];
        if (begin == end) sd_dwFree[l] = 0;
        for (var d = begin; d < end; d++) { sd_dwLook[d] = l; sd_dwNext[d] = d; if (d == begin) sd_dwNext[d] = 0; }
    }
}
function sd_dwClear(s) {
    var d = sd_dwHead[s];
    sd_dwBack = 0;
    while (d != 0) {
        const on = sd_dwShown[d - 1]; if (on != 0) sd_dwHang += 1;
        sd_dwBack += 1;
        const n = sd_dwNext[d - 1]; const l = sd_dwLook[d - 1];
)SD" + std::string(plan.pairs ? "        if (l > 4) sd_dwBack += 1;\n" : "") + R"SD(        sd_dwNext[d - 1] = sd_dwFree[l]; sd_dwFree[l] = d;
        d = n;
    }
    sd_dwHead[s] = 0; sd_dwDirty = 1;
}
function sd_dwDot(s, look, x, y) {
)SD" + std::string(plan.stay ? "    if (sd_dwStay != 0) { sd_dwStayDot(look, x, y); return; }\n" : "") + R"SD(    const d = sd_dwFree[look];
    sd_dwNeed += 1;
    if (d == 0) return;
    const on = sd_dwShown[d - 1]; if (on != 0) sd_dwHang -= 1;
    sd_dwFree[look] = sd_dwNext[d - 1];
    sd_dwNext[d - 1] = sd_dwHead[s]; sd_dwHead[s] = d;
    sd_dwX[d - 1] = x; sd_dwY[d - 1] = y; sd_dwGot += 1;
}
)SD" + std::string(!plan.pairs ? "" : R"SD(// Two pixels in one sprite: `both` is the kind, `a` and `b` the looks of the upper and the lower one (when no such sprite is free).
function sd_dwTwo(s, both, a, b, x, y) {
    const d = sd_dwFree[both];
    if (d == 0) { sd_dwDot(s, a, x, y); sd_dwDot(s, b, x, y + 1); return; }
    const on = sd_dwShown[d - 1]; if (on != 0) sd_dwHang -= 1;
    sd_dwFree[both] = sd_dwNext[d - 1];
    sd_dwNext[d - 1] = sd_dwHead[s]; sd_dwHead[s] = d;
    sd_dwX[d - 1] = x; sd_dwY[d - 1] = y; sd_dwNeed += 2; sd_dwGot += 2;
}
function sd_dwPairs(s, w, h, looks, outline) {
    const all = w * h;
    for (var i = 0; i < all; i++) {  // (what each place shows, from bit 4: its look + 1, 6: two shadows)
        const m = sd_dwMask[i]; const level = m & 7; var k = 0;
        if (level != 0) { const look = (looks >> (level * 4)) & 15; if (look != 15) k = look + 1; }
        else if (outline == 3) { if (i > w) { const before = sd_dwMask[i - w - 1] & 7; if (before != 0) k = 5; } }
        else if (m == 8 && outline > 0) { k = 4 + outline; }
        if (k != 0) sd_dwMask[i] = m + k * 16;
    }
    var x = 0; var y = 0;
    for (var i = 0; i < all; i++) {
        const m = sd_dwMask[i];
        if (m != 0) {
            const k = m >> 4;
            if (k == 6) { sd_dwDot(s, 4, x, y); sd_dwDot(s, 4, x, y); }
            else if (k != 0) {
                var n = 0; var both = 0;
                if (i + w < all) n = sd_dwMask[i + w] >> 4;
                if (n == k) { both = 4 + k; } else if (n == 5) { both = 9 + k; }
                if (both != 0) { sd_dwTwo(s, both, k - 1, n - 1, x, y); sd_dwMask[i + w] = 0; }
                else { sd_dwDot(s, k - 1, x, y); }
            }
            sd_dwMask[i] = 0;
        }
        x += 1; if (x == w) { x = 0; y += 1; }
    }
}
)SD") + R"SD(function sd_dwSide(i) { const m = sd_dwMask[i]; if (m < 8) sd_dwMask[i] = m + 8; }
function sd_dwMark(i, w, level) {
    const m = sd_dwMask[i];
    sd_dwMask[i] = (m & 8) + level;
    sd_dwSide(i - 1); sd_dwSide(i + 1); sd_dwSide(i - w); sd_dwSide(i + w);
}
// The mask's pixels become dots: first the shape, so that a small budget loses the outline first.
function sd_dwMake(s, w, h, looks, outline) {
    const all = w * h;
    var x = 0; var y = 0;
)SD" + std::string(plan.stay ? "    if (sd_dwStay != 0 && sd_dwMode == 1) { sd_dwStayX -= w / 2; sd_dwStayY -= h / 2; }\n" : "") + R"SD(    sd_dwNeed = 0; sd_dwGot = 0;
)SD" + std::string(!plan.pairs ? "" : "    if (sd_dwSingle[s] == 0) { sd_dwPairs(s, w, h, looks, outline); } else {\n") + R"SD(    for (var i = 0; i < all; i++) {
        const level = sd_dwMask[i] & 7;
        if (level != 0) {
            const look = (looks >> (level * 4)) & 15;
            if (look != 15) { sd_dwDot(s, look, x, y); } else { sd_dwMask[i] = 0; }
        }
        x += 1; if (x == w) { x = 0; y += 1; }
    }
    if (outline == 3) {  // a shadow: at the lower right of each pixel (from the end, so the pixels before it are still there)
        x = w; y = h - 1;
        for (var i = all; i > 0; i--) {
            x -= 1;
            const m = sd_dwMask[i - 1];
            if (i > w + 1) {
                if ((m & 7) == 0) { const before = sd_dwMask[i - w - 2] & 7; if (before != 0) sd_dwDot(s, 4, x, y); }
            }
            if (m != 0) sd_dwMask[i - 1] = 0;
            if (x == 0) { x = w; y -= 1; }
        }
    } else {
    x = 0; y = 0;
    for (var i = 0; i < all; i++) {
        const m = sd_dwMask[i];
        if (m == 8 && outline > 0) { sd_dwDot(s, 4, x, y); if (outline > 1) { sd_dwDot(s, 4, x, y); } }
        if (m != 0) sd_dwMask[i] = 0;
        x += 1; if (x == w) { x = 0; y += 1; }
    }
    }
)SD" + std::string(plan.pairs ? "    }\n" : "") + std::string(plan.stay ? "    if (sd_dwStay != 0) return;\n" : "") + R"SD(    sd_dwWide[s] = w; sd_dwHigh[s] = h; sd_dwNew[s] = 1;
    if (sd_dwGot < sd_dwBack) sd_dwGive += 1;
    sd_dwShort[s] = 0; if (sd_dwGot < sd_dwNeed) sd_dwShort[s] = sd_dwGive + 1;
)SD" + error + R"SD(}
function sd_dwPut(s, place, x, y) { )SD" + std::string(plan.stay ? "if (sd_dwStay != 0) { sd_dwStayX = x; sd_dwStayY = y; return; } " : "") + R"SD(sd_dwPlace[s] = place; sd_dwPx[s] = x; sd_dwPy[s] = y; }
function sd_dwHide(s) { if (sd_dwPlace[s] != 0) { sd_dwClear(s); sd_dwPlace[s] = 0; sd_dwGive += 1; } }
// Whether a box on the map is outside the view of this computer's player. (+ 4096: a box can begin past the map's edge)
function sd_dwOutside(x, y, w, h) {
    const bx = x + 4096; const by = y + 4096; const vx = sd_dwVx + 4096; const vy = sd_dwVy + 4096;
    if (bx >= vx + )SD" + std::to_string(kDrawViewWidth + kDrawViewEdge) + R"SD( || bx + w + )SD" + std::to_string(kDrawViewEdge) + R"SD( <= vx) return 1;
    if (by >= vy + )SD" + std::to_string(kDrawViewHeight + kDrawViewEdge) + R"SD( || by + h + )SD" + std::to_string(kDrawViewEdge) + R"SD( <= vy) return 1;
    return 0;
}
// A part that the player does not look at gives its dots to the others. It is made again when the view comes to it.
function sd_dwAway(s, place, x, y, w, h) {
)SD" + std::string(plan.stay ? "    if (sd_dwStay != 0) return 0;\n" : "") + R"SD(    if (place == 2) return 0;
    var bx = x; var by = y;
    if (place == 1) { bx -= w / 2; by -= h / 2; }
    const out = sd_dwOutside(bx, by, w, h);
    if (out == 1) sd_dwHide(s);
    return out;
}
function sd_dwSame(s, key) {
)SD" + std::string(plan.stay ? "    if (sd_dwStay != 0) return 0;\n" : "") + R"SD(    if (sd_dwStarted == 0) sd_dwStart();
    if (sd_dwPlace[s] != 0 && sd_dwKey[s] == key) {
        const short = sd_dwShort[s];  // (too few dots the last time: again when others gave some back)
        if (short == 0 || short == sd_dwGive + 1) return 1;
    }
    sd_dwClear(s); sd_dwKey[s] = key;
    return 0;
}
)SD";
    c += R"SD(function sd_dwIcon(s, icon, place, x, y, outline) {
    sd_dwAt = sd_dwIconAt[icon]; sd_dwLeft = 0;
    const w = sd_dwBits(8); const h = sd_dwBits(8);
    const away = sd_dwAway(s, place, x, y, w + 2, h + 2); if (away == 1) return;
    const was = sd_dwSame(s, 0x40000000 + icon * 4 + outline);
    sd_dwPut(s, place, x, y);
    if (was == 1) return;
    sd_dwAt = sd_dwIconAt[icon]; sd_dwLeft = 0; sd_dwBits(16);
    const wide = w + 2; const end = w * h;
    var level = sd_dwBits(2); var n = 0; var px = 0; var i = wide + 1;
    while (n < end) {
        var run = sd_dwRun();
        n += run;
        while (run > 0) {
            if (level != 0) sd_dwMark(i, wide, level);
            i += 1; px += 1; run -= 1;
            if (px == w) { px = 0; i += 2; }
        }
        // the next run's level is another one of the four
        if (n < end) { const step = sd_dwBits(1); if (step == 1) { const b = sd_dwBits(1); level += 2 + b; } else { level += 1; } level = level & 3; }
    }
    sd_dwMake(s, wide, h + 2, sd_dwIconLooks[icon], outline);
}
function sd_dwText(s, text, font, look, place, x, y, outline) {
    const high = sd_dwLine[font] + 2; const space = sd_dwSpace[font]; const letters = font * 95 - 32;
    var key = 77 + font * 128 + look * 8 + outline; var wide = 2; var p = text;
    while (1) {
        const c = bread(p); if (c == 0) break;
        key = key * 16777619 + c;
        var add = 0;
        if (c == 32) { add = space; }
        else if (c == 1) { if (wide > 2) wide -= 1; }  // the next letter is 1 pixel nearer
        else if (c > 32 && c < 127) { const g = sd_dwGlyph[letters + c]; if (g != 0) { sd_dwAt = g - 1; sd_dwLeft = 0; add = sd_dwBits(5); add += 1; } }
        if ((wide + add) * high > )SD" + C + R"SD() break;  // (no room for more letters)
        wide += add; p += 1;
    }
    const away = sd_dwAway(s, place, x, y, wide, high); if (away == 1) return;
    const was = sd_dwSame(s, key);
    sd_dwPut(s, place, x, y);
    if (was == 1) return;
    var end = p;  // (a const would be p itself)
    p = text; var at = 1;
    while (p < end) {
        const c = bread(p);
        p += 1;
        if (c == 32) { at += space; continue; }
        if (c == 1) { if (at > 1) at -= 1; continue; }
        if (c < 32 || c > 126) continue;
        const g = sd_dwGlyph[letters + c]; if (g == 0) continue;
        sd_dwAt = g - 1; sd_dwLeft = 0;
        const gw = sd_dwBits(5); const gh = sd_dwBits(5); const ox = sd_dwBits(5); const oy = sd_dwBits(5);
        var row = (1 + oy) * wide + at + ox;
        for (var j = 0; j < gh; j++) {
            for (var k = 0; k < gw; k++) { const b = sd_dwBit(); if (b == 1) sd_dwMark(row + k, wide, 1); }
            row += wide;
        }
        at += gw + 1;
    }
    sd_dwMake(s, wide, high, look * 16, outline);
}
// The icon of a button: its pixels from (ix, iy) of the box, which is `w` by `h`. A bright one has the level `bright`.
function sd_dwBadge(icon, wide, ix, iy, w, h, bright) {
    sd_dwAt = sd_dwIconAt[icon]; sd_dwLeft = 0;
    const iw = sd_dwBits(8); const ih = sd_dwBits(8);
    const end = iw * ih; const right = ix + iw; const back = wide - iw;
    var level = sd_dwBits(2); var n = 0; var x = ix; var y = iy; var i = (iy + 1) * wide + ix + 1;
    while (n < end) {
        var run = sd_dwRun();
        n += run;
        while (run > 0) {
            if (level > 1 && x < w && y < h) { var l = 1; if (level == 3) l = bright; sd_dwMark(i, wide, l); }
            i += 1; x += 1; run -= 1;
            if (x == right) { x = ix; y += 1; i += back; }
        }
        if (n < end) { const step = sd_dwBits(1); if (step == 1) { const b = sd_dwBits(1); level += 2 + b; } else { level += 1; } level = level & 3; }
    }
}
// A button in its box: `style` 0 no frame, 1 brackets, 2 a whole frame. `looks`, `over`: its colors, and those under the mouse
// (4 bits each for the letters, the hotkey's letter and the frame). `badge`: 0 no icon, else 2 times its number from 1, + 1 over the text. `n`: its number for a click. Only for this computer's player.
function sd_dwButton(s, n, text, font, looks, over, style, key, badge, w, h, can, place, x, y, outline) {
    var bx = x + 1; var by = y + 1;
    if (place == 1) { bx = x - (w + 2) / 2 + 1; by = y - (h + 2) / 2 + 1; }
    const my = dwread_epd(EPD(0x6CDDC8));
    var mx = dwread_epd(EPD(0x6CDDC4)); var ty = my;
    if (place != 2) { mx += dwread_epd(EPD(0x62848C)); ty += dwread_epd(EPD(0x6284A8)); }
    mx -= bx; ty -= by;
    var state = 0; var colors = looks; var frame = style; var letter = key;
    if (can == 0) { state = 2; colors = 0x3330; frame = 0; letter = 0; }
    else {
        if (sd_dwFound == 0 && mx < w && ty < h && my < 346) {  // (below it, the game's console is over the map)
            sd_dwFound = 1;
            if (sd_dwOver != 0 && sd_dwOver != s + 1) { sd_dwClear(sd_dwOver - 1); sd_dwKey[sd_dwOver - 1] = 0; }  // (the last one gives its pixels back now, and is made again)
            sd_dwOver = s + 1;
            state = 1; colors = over; if (frame == 0) frame = 1;
            if (sd_dwPress == 1) sd_dwPicked = n;
        }
        const hit = sd_dwKeyIs[key]; if (hit == 2) sd_dwPicked = n;
    }
    if (state != 1 && sd_dwOver == s + 1) sd_dwOver = 0;
    const away = sd_dwAway(s, place, x, y, w + 2, h + 2); if (away == 1) return;
    const space = sd_dwSpace[font]; const letters = font * 95 - 32;
    var iw = 0; var ih = 0; var tx = 0; var room = w; const over_ = badge & 1;
    if (badge != 0) {
        sd_dwAt = sd_dwIconAt[badge / 2 - 1]; sd_dwLeft = 0;
        iw = sd_dwBits(8); ih = sd_dwBits(8);
        if (over_ == 0) { tx = iw + 5; if (tx > w) tx = w; room = w - tx; }
    }
    var hash = 99 + state; var long = 0; var p = text;
    while (1) {
        const c = bread(p); if (c == 0) break;
        var add = 0;
        if (c == 32) { add = space; }
        else if (c > 32 && c < 127) { const g = sd_dwGlyph[letters + c]; if (g != 0) { sd_dwAt = g - 1; sd_dwLeft = 0; add = sd_dwBits(5); add += 1; } }
        if (long + add > room) break;
        hash = hash * 16777619 + c;
        if (c == 1 && long > 0) { long -= 1; }
        long += add; p += 1;
    }
    const was = sd_dwSame(s, hash);
    sd_dwPut(s, place, x, y);
    if (was == 1) return;
    const wide = w + 2;
    if (frame != 0) {
        var arm = h / 5; if (arm < 3) arm = 3;
        if (arm > w / 2) arm = w / 2;
        const low = h * wide;
        var i = wide + 1; var cut = 0;
        if (frame == 2 && w >= 12 && h >= 12) {  // (a whole frame has round corners)
            cut = 4;
            const r2 = wide * 3; const r3 = wide * 4; const l2 = low - wide * 2; const l3 = low - wide * 3; const l1 = low - wide;
            sd_dwMark(r2 + 2, wide, 3); sd_dwMark(r3 + 2, wide, 3); sd_dwMark(r2 + w - 1, wide, 3); sd_dwMark(r3 + w - 1, wide, 3);
            sd_dwMark(l2 + 2, wide, 3); sd_dwMark(l3 + 2, wide, 3); sd_dwMark(l2 + w - 1, wide, 3); sd_dwMark(l3 + w - 1, wide, 3);
            for (var k = 3; k < 5; k++) {
                sd_dwMark(wide * 2 + k, wide, 3); sd_dwMark(wide * 2 + w + 1 - k, wide, 3);
                sd_dwMark(l1 + k, wide, 3); sd_dwMark(l1 + w + 1 - k, wide, 3);
            }
        }
        for (var k = 0; k < h; k++) { if (k >= cut && k + cut < h) { sd_dwMark(i, wide, 3); sd_dwMark(i + w - 1, wide, 3); } i += wide; }
        for (var k = cut; k + cut < w; k++) { if (frame == 2 || k < arm || k + arm >= w) { sd_dwMark(wide + 1 + k, wide, 3); sd_dwMark(low + 1 + k, wide, 3); } }
    }
    var end = p;
    p = text;
    var at = tx + (room - long) / 2 + 1; var top = 1; const line = sd_dwLine[font];
    if (h > line) top += (h - line) / 2;
    if (badge != 0) {
        var ix = 3; var iy = 0; var used = ih;
        if (over_ == 1 && end != text) used += line;
        if (over_ == 1 || end == text) { if (w > iw) { ix = (w - iw) / 2; } else { ix = 0 - (iw - w) / 2; } }  // (less than 0: the frame's empty edge is outside)
        if (h > used) { iy = (h - used) / 2; } else { iy = 0 - (used - h) / 2; }
        if (over_ == 1) top = iy + ih + 1;
        var bright = 2; if ((colors & 0xF0) == 0) bright = 1;  // (in white it has one color)
        sd_dwBadge(badge / 2 - 1, wide, ix, iy, w, h, bright);
    }
    while (p < end) {
        const c = bread(p);
        p += 1;
        if (c == 32) { at += space; continue; }
        if (c == 1) { at -= 1; continue; }
        if (c < 32 || c > 126) continue;
        const g = sd_dwGlyph[letters + c]; if (g == 0) continue;
        var level = 1;
        if (letter > 27 && (c == letter || c == letter + 32)) { level = 2; letter = 0; }
        sd_dwAt = g - 1; sd_dwLeft = 0;
        const gw = sd_dwBits(5); const gh = sd_dwBits(5); const ox = sd_dwBits(5); const oy = sd_dwBits(5);
        var row = (top + oy) * wide + at + ox;
        for (var j = 0; j < gh; j++) {
            if (top + oy + j <= h) { for (var k = 0; k < gw; k++) { const b = sd_dwBit(); if (b == 1) sd_dwMark(row + k, wide, level); } }
            row += wide;
        }
        at += gw + 1;
    }
    sd_dwMake(s, wide, h + 2, colors, outline);
}
// Before the drawings of a frame: whether this computer's player pressed the left mouse button or a hotkey just now.
function sd_drawMouse() {
    sd_dwPress = 0; sd_dwPicked = 0; sd_dwFound = 0;
    if (MemoryX(0x6CDDC0, Exactly, 2, 2)) { if (sd_dwHeld == 0) sd_dwPress = 1; sd_dwHeld = 1; } else { sd_dwHeld = 0; }
    for (var i = 0; i < sd_dwKeyCount; i++) {
        const key = sd_dwKeys[i]; const down = bread(0x596A18 + key); var now = 0;
        if (down != 0) { const was = sd_dwKeyIs[key]; now = 1; if (was == 0 && Memory(0x68C144, Exactly, 0)) now = 2; }  // (not while the player types in the chat)
        sd_dwKeyIs[key] = now;
    }
}
function sd_drawPicked() { return sd_dwPicked; }
// A click that came to all computers: it counts when the player sees the button and it is on.
function sd_drawClick(p, n) {
    sd_dwClick[p] = 0;
    if (n == 0 || n > )SD" + K + R"SD() return;
    const d = sd_dwOwner[n - 1];
    if (sd_dwOpen[d * 8 + p] != 0 && sd_dwOff[(n - 1) * 8 + p] == 0) sd_dwClick[p] = n;
}
function sd_drawClicked(p, n) {
    var who = p; if (who == 13) who = getcurpl();
    if (who > 7) return 0;
    if (sd_dwClick[who] == n) return 1;
    return 0;
}
function sd_drawTurn(p, s, off) {
    var i = p; var end = p + 1;
    if (p == 255) { i = 0; end = 8; }
    if (i > 7) return;
    while (i < end) { sd_dwOff[s * 8 + i] = off; i += 1; }
}
function sd_drawSay(p, t, text) {
    if (p > 7) return;
    const to = sd_dwSaid + (t * 8 + p) * )SD" + std::to_string(kDrawSaid) + R"SD(; var n = 0;
    while (n < )SD" + std::to_string(kDrawSaid - 1) + R"SD() { const b = bread(text + n); if (b == 0) break; bwrite(to + n, b); n += 1; }
    bwrite(to + n, 0);
    sd_dwIsSaid[t * 8 + p] = 1;
}
function sd_drawSaid(t, text) {  // what a label says to the current player
    const k = t * 8 + getcurpl();
)SD" + std::string(plan.stay ? "    if (sd_dwStay != 0) {  // (for all players: what it says to the current player, or to the first one that it says something to)\n        if (getcurpl() < 8 && sd_dwIsSaid[k] != 0) return sd_dwSaid + k * " + std::to_string(kDrawSaid) + ";\n"
                                          "        for (var p = 0; p < 8; p++) { if (sd_dwIsSaid[t * 8 + p] != 0) return sd_dwSaid + (t * 8 + p) * " + std::to_string(kDrawSaid) + "; }\n        return text;\n    }\n" : "") + R"SD(    if (sd_dwIsSaid[k] == 0) return text;
    return sd_dwSaid + k * )SD" + std::to_string(kDrawSaid) + R"SD(;
}
// Before the triggers of a frame: how far the player's scrolling moved the view since the last one. It moves that far again
// before the frame shows. (A trigger that moves the view does it at once.)
function sd_drawView() {
    sd_dwStepX = dwread_epd(EPD(0x62848C)) - sd_dwOx; sd_dwStepY = dwread_epd(EPD(0x6284A8)) - sd_dwOy;
}
function sd_drawCycle() {
    if (sd_dwStarted == 0) sd_dwStart();
    if (sd_dwSized == 0) {  // on all computers in the same frame
        sd_dwSized = 1;
        dwwrite_epd(EPD(0x6617C8 + 33 * 8), 0xFF9CFF9C); dwwrite_epd(EPD(0x6617CC + 33 * 8), 0xFF9CFF9C);
    }
    const sx = dwread_epd(EPD(0x62848C)); const sy = dwread_epd(EPD(0x6284A8));
    var px = sx; var py = sy;
    if (sd_dwStepX + 40 <= 80) px += sd_dwStepX;
    if (sd_dwStepY + 40 <= 80) py += sd_dwStepY;
    sd_dwOx = sx; sd_dwOy = sy;
    var force = 0;
    if (sd_pictures.sd_pcStill() == 0) return;
    if (sd_dwAll == 0) { force = 1; if (sd_pictures.sd_pcReady >= )SD" + N + R"SD() { sd_dwAll = 1; )SD" + room + R"SD(} }
    while (sd_dwTyped < sd_pictures.sd_pcReady && sd_dwTyped < )SD" + N + R"SD() { const sp = sd_pictures.sd_pcSprite[sd_dwTyped]; if (sp != 0) { wwrite(sp + 8, 0); } sd_dwTyped += 1; }
    if (sd_pictures.sd_pcCarrier == 0) return;
    sd_pictures.sd_pcBorrow();
    const see = bread(0x663238 + 33);
    bwrite(0x663238 + 33, 0);
    const rest = sd_pictures.sd_pcRest();
    if (sd_dwDirty == 1) {
        sd_dwDirty = 0;
        for (var l = 0; l < )SD" + L + R"SD(; l++) {
            var d = sd_dwFree[l];
            while (d != 0 && sd_dwHang > 0) {  // (most of them are the first ones)
                const on = sd_dwShown[d - 1];
                if (on == 1) { sd_pictures.sd_pcPut(d - 1, 8, rest); }
                if (on != 0) { sd_dwHang -= 1; sd_dwShown[d - 1] = 0; }
                d = sd_dwNext[d - 1];
            }
        }
    }
    const mw = wread(0x57F1D4) * 32; const mh = wread(0x57F1D6) * 32;
    for (var s = 0; s < )SD" + K + R"SD(; s++) {
        const place = sd_dwPlace[s];
        if (place == 0) continue;
        var x0 = sd_dwPx[s]; var y0 = sd_dwPy[s];
        y0 -= )SD" + std::to_string(kPixelDrop) + R"SD(;  // (the image has its pixel that far below the sprite)
)SD" + std::string(plan.pairs ? "        x0 -= " + std::to_string(kPairRight) + ";  // (and that far to the right)\n" : "") + R"SD(        if (place == 2) { x0 += px; y0 += py; } else if (place == 1) { x0 -= sd_dwWide[s] / 2; y0 -= sd_dwHigh[s] / 2; }
        if (force == 0 && sd_dwNew[s] == 0 && sd_dwLx[s] == x0 && sd_dwLy[s] == y0) continue;
        sd_dwNew[s] = 0; sd_dwLx[s] = x0; sd_dwLy[s] = y0;
        var d = sd_dwHead[s];
        while (d != 0) {
            const i = d - 1;
            const x = x0 + sd_dwX[i]; const y = y0 + sd_dwY[i];
            if (x < mw && y < mh) { sd_pictures.sd_pcPut(i, x, y); sd_dwShown[i] = 1; }
            else { if (sd_dwShown[i] == 1) { sd_pictures.sd_pcPut(i, 8, rest); } sd_dwShown[i] = 2; }  // (past the map's edge)
            d = sd_dwNext[i];
        }
    }
    // Also when no dot moved here: another flying unit can push the carrier, and it goes back on all computers in the same frame.
    sd_pictures.sd_pcLift(); sd_pictures.sd_pcPutDone();
    const fl = EPD(sd_pictures.sd_pcCarrier) + 0xDC / 4; dwwrite_epd(fl, dwread_epd(fl) & 0xFFFBFFFF);
    bwrite(0x663238 + 33, see);
    sd_pictures.sd_pcGiveBack();
}
// The blocks: player p (255: all players) sees drawing d from now on, or no longer. Every computer knows who sees what.
function sd_dwSet(p, d, place, x, y) {
    var i = p; var end = p + 1;
    if (p == 255) { i = 0; end = 8; }
    if (i > 7) return;
    while (i < end) {
        const k = d * 8 + i;
        sd_dwOpen[k] = place; sd_dwOpenX[k] = x; sd_dwOpenY[k] = y;
        i += 1;
    }
}
function sd_drawHide(p, d) {
    sd_dwSet(p, d, 0, 0, 0);
    if (p == 255 || p == getuserplayerid()) {
        const end = sd_dwFirst[d + 1];
        for (var s = sd_dwFirst[d]; s < end; s++) sd_dwHide(s);
    }
}
function sd_drawShow(p, d, place, x, y) {  // (it takes the place of the other drawings of its slot)
    const slot = sd_dwSlot[d];
    for (var o = 0; o < sd_dwDrawings; o++) { if (o != d && sd_dwSlot[o] == slot) sd_drawHide(p, o); }
    sd_dwSet(p, d, place, x, y);
}
// In each frame: whether player p sees drawing d, and where. `w`, `h`: its size when it has more than one part, else 0.
function sd_drawOpen(p, d, w, h) {
    const k = d * 8 + p;
    const place = sd_dwOpen[k];
    if (place == 0) return 0;
    sd_dwHere = 0; if (p == getuserplayerid()) sd_dwHere = 1;
    sd_dwMode = place; sd_dwBx = sd_dwOpenX[k]; sd_dwBy = sd_dwOpenY[k];
    if (place == 1) {
        const l = EPD(0x58DC60) + 5 * (sd_dwBx - 1);
        sd_dwBx = (dwread_epd(l) + dwread_epd(l + 2)) / 2; sd_dwBy = (dwread_epd(l + 1) + dwread_epd(l + 3)) / 2;
        if (w > 0) { sd_dwMode = 3; sd_dwBx -= w / 2; sd_dwBy -= h / 2; }
    }
    if (sd_dwHere == 1 && place != 2) {
        const vx = dwread_epd(EPD(0x62848C)); const vy = dwread_epd(EPD(0x6284A8));
        if (vx != sd_dwVx || vy != sd_dwVy) {  // (the view moved: the parts that left it give their dots back before others come)
            sd_dwVx = vx; sd_dwVy = vy;
            for (var s = 0; s < )SD" + K + R"SD(; s++) {
                const at = sd_dwPlace[s];
                if (at == 1 || at == 3) sd_dwAway(s, at, sd_dwPx[s], sd_dwPy[s], sd_dwWide[s], sd_dwHigh[s]);
            }
        }
    }
    return 1;
}
// The parts of the open drawing.
function sd_drawBitmap(s, bitmap, x, y, outline) {
    if (sd_dwHere == 0) return;
    var px = sd_dwBx; var py = sd_dwBy;
    if (sd_dwMode != 1) { px += x; py += y; }  // (the only part, at a location: its middle is there)
    sd_dwIcon(s, bitmap, sd_dwMode, px, py, outline);
}
function sd_drawText(s, text, font, look, x, y, outline) {
    if (sd_dwHere == 0) return;
    var px = sd_dwBx; var py = sd_dwBy;
    if (sd_dwMode != 1) { px += x; py += y; }
    sd_dwText(s, text, font, look, sd_dwMode, px, py, outline);
}
function sd_drawButton(s, text, font, looks, over, style, key, badge, w, h, x, y, outline) {
    if (sd_dwHere == 0) return;
    var px = sd_dwBx; var py = sd_dwBy;
    if (sd_dwMode != 1) { px += x; py += y; }
    var can = 1; if (sd_dwOff[s * 8 + getcurpl()] != 0) can = 0;
    sd_dwButton(s, s + 1, text, font, looks, over, style, key, badge, w, h, can, sd_dwMode, px, py, outline);
}
)SD" + stayCode;
    return c;
}

}  // namespace stardraft
