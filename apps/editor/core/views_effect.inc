// The effect page (docs/spec/triggers.md, TRG-256 on): a variable of the kind Effect, in the Elements workspace. The
// stage shows the effect on the map's terrain as it plays: a layer is dragged to its place, and its arrow says where it
// moves. Under it the frames of the selected layer's image (one: a still picture, several: an animation) and the
// timeline; at the right the layers (the top one first), the color and the place. An effect with no layer shows the
// ready-made ones, playing.
//
// The pictures are the game's, drawn as Remastered draws them (docs/dev/in-game-checks.md, "Effects"): in HD or in SD, as
// View > Graphics says.

// A layer can have a pattern: copies of it in a ring, a cross, a fan, a spiral, a trail or an area. It is in the layer's right-click
// menu. Only for a layer that has one, the page shows the patterns as tiles, the shape with its handle on the stage, the
// copies as dots and the delay's handle on the timeline. The mouse on a color or a pattern shows it on the stage.

namespace effectpage {

using stardraft::EffectLayer;
using stardraft::EffectLook;
using stardraft::EffectPattern;

constexpr draw::Color kOnStage = draw::rgb(236, 176, 84);  // a pattern on the stage: the terrain is dark in the light theme too
constexpr double kFrameSeconds = 0.042;  // a game frame at Fastest

// One image frame of a look onto `s`, its origin at s's origin plus (dx, dy) game pixels. `k`: s's pixels per game pixel
// (kHdScale: the HD art, 1: SD). `s` has the ground already: a shadow and a cloak change what is under them.
inline void drawLookOn(Sprite& s, int k, int image, int frame, EffectLook look, int owner, int dx, int dy, bool flip = false) {
    UnitSprites& sp = dataSprites();
    const stardraft::EffectLookInfo& info = stardraft::effectLook(look);
    int own = sp.drawFunction(image);
    if (own == 11 || own == 12 || own == 13 || own == 15 || own == 17) own = 0;  // (as sd_fxMake: these need more than an image)
    const bool flat = info.color >= 0;
    const int df = flat ? 0 : info.draw < 0 ? own : info.draw;
    const Tileset& ts = shellState().ed->tileset();
    Sprite scratch;
    const auto blank = [&] {
        scratch.width = s.width, scratch.height = s.height, scratch.originX = s.originX, scratch.originY = s.originY;
        scratch.rgba.assign(s.rgba.size(), 0);
    };
    if (k > 1) {
        if (!flat && !drawFunctionLooks(df)) return void(drawImageHd(s, image, frame, flip, owner, dx, dy, df));
        blank();
        if (!drawImageHd(scratch, image, frame, flip, owner, dx, dy, own == 9 ? 9 : 0)) return;
        if (!flat && df != 6) return compositeLookHd(s, scratch, df, lookLevel(df), k, hdFrameRect(image, frame, flip, s, dx, dy));
        for (size_t i = 0; i < s.rgba.size(); i += 4) {
            const uint8_t* c = &scratch.rgba[i];
            if (!c[3]) continue;
            // A flat color keeps how see-through a glow is; half see-through is the image over what is under it.
            if (flat) lookOver(&s.rgba[i], float(info.rgb >> 16 & 255), float(info.rgb >> 8 & 255), float(info.rgb & 255), c[3] / 255.0f);
            else lookOver(&s.rgba[i], c[0], c[1], c[2], c[3] / 510.0f);
        }
        return;
    }
    if (!flat && !drawFunctionLooksSd(df) && df != 10) return sp.drawImage(s, image, frame, flip, uint8_t(owner), ts, dx, dy, UnitSprites::Blend::Normal);
    blank();
    sp.drawImage(scratch, image, frame, flip, uint8_t(owner), ts, dx, dy, UnitSprites::Blend::Index);
    if (!flat) return compositeLookSd(s, scratch, image, df, lookLevel(df), ts, sp, sdFrameRect(sp, image, frame, flip, s, dx, dy));
    const std::vector<uint8_t>& glow = sp.tilesetTable(ts, "ofire");
    for (size_t i = 0; i < s.rgba.size(); i += 4) {
        const uint8_t* c = &scratch.rgba[i];
        if (!c[3]) continue;
        float a = 1;
        if (own == 9) {  // a glow: as see-through as its light is dark, in steps
            const size_t row = size_t(c[0]) - 1;
            if (!c[0] || (row + 1) * 256 > glow.size()) continue;
            const Rgb& l = ts.palette[glow[row * 256]];
            a = std::min(1.0f, std::ceil(std::max({l.r, l.g, l.b}) / 48.0f) / 4.0f);
        }
        lookOver(&s.rgba[i], float(info.rgb >> 16 & 255), float(info.rgb >> 8 & 255), float(info.rgb & 255), a);
    }
}

// The same, but only the part of `s` round the frame is worked on: an area of rain is a hundred small images.
inline void drawLook(Sprite& s, int k, int image, int frame, EffectLook look, int owner, int dx, int dy, bool flip = false) {
    const LookRect r = k > 1 ? hdFrameRect(image, frame, flip, s, dx, dy) : sdFrameRect(dataSprites(), image, frame, flip, s, dx, dy);
    const int more = k == 1 && dataSprites().drawFunction(image) == 8 ? 256 : 16 * k;  // (some draw functions take what is beside a pixel: 8 in SD as far as its number says)
    const int x0 = std::max(0, r.x - more), y0 = std::max(0, r.y - more), x1 = std::min(s.width, r.x + r.w + more), y1 = std::min(s.height, r.y + r.h + more);
    if (r.w > 0 && r.h > 0 && (x1 <= x0 || y1 <= y0)) return;  // (past the edge)
    if (r.w <= 0 || r.h <= 0 || int64_t(x1 - x0) * (y1 - y0) * 2 > int64_t(s.width) * s.height) return drawLookOn(s, k, image, frame, look, owner, dx, dy, flip);
    Sprite part;
    part.width = x1 - x0, part.height = y1 - y0, part.originX = s.originX - x0, part.originY = s.originY - y0;
    part.rgba.resize(size_t(part.width) * size_t(part.height) * 4);
    const size_t row = size_t(part.width) * 4;
    const auto at = [&](int y) { return (size_t(y0 + y) * size_t(s.width) + size_t(x0)) * 4; };
    for (int y = 0; y < part.height; ++y) std::copy_n(&s.rgba[at(y)], row, &part.rgba[size_t(y) * row]);
    drawLookOn(part, k, image, frame, look, owner, dx, dy, flip);
    for (int y = 0; y < part.height; ++y) std::copy_n(&part.rgba[size_t(y) * row], row, &s.rgba[at(y)]);
}

inline int framesOf(int image) {
    if (!shellState().ed) return 0;
    const Grp* g = dataSprites().grp(image);
    return g ? int(g->frames.size()) : 0;
}

// The images that turn, with their frames (stardraft::effectLayerTurns).
inline int turnFrames(int image) { return shellState().ed && dataSprites().turns(image) ? framesOf(image) : 0; }
// A layer's copies and a frame of it as they show in a direction (0 to 31; 0: up, as the effect is made).
inline std::vector<EffectLayer> copiesTo(const EffectLayer& l, int direction) {
    std::vector<EffectLayer> all = stardraft::effectCopies(l);
    for (EffectLayer& copy : all) stardraft::effectTurn(direction, copy.x, copy.y), stardraft::effectTurn(direction, copy.moveX, copy.moveY);
    return all;
}
inline stardraft::EffectFrame frameTo(const EffectLayer& l, int frame, int direction) {
    if (!direction || !stardraft::effectLayerTurns(l, turnFrames)) return {frame, false};
    return stardraft::effectFrameTurned(frame, direction);
}

// How far the layers go from the effect's place, in game pixels.
inline int reach(const std::vector<EffectLayer>& layers) {
    int most = 48;
    for (const EffectLayer& l : layers) {
        const Grp* g = dataSprites().grp(l.image);
        const Grp::Frame* f = g && size_t(l.first) < g->frames.size() ? &g->frames[size_t(l.first)] : nullptr;
        const int half = (f ? std::max<int>(f->width, f->height) / 2 : 24) + (l.pattern == EffectPattern::None ? 0 : l.size);
        most = std::max({most, std::abs(l.x) + half, std::abs(l.y) + half, std::abs(l.x + l.moveX) + half, std::abs(l.y + l.moveY) + half});
    }
    return most;
}

// `since`: as effectCopyTime has it.
inline void drawLayers(Sprite& out, int k, const std::vector<EffectLayer>& layers, int time, int since, int owner, int direction = 0);
// The effect at `time` on the map's terrain, w x h game pixels (at most 512) round its place. Returns the picture's pixels
// per game pixel, 0 with no map. `since`: as effectCopyTime has it.
inline int picture(const std::vector<EffectLayer>& layers, int time, int since, int owner, int w, int h, Sprite& out, int direction = 0) {
    if (!shellState().ed) return 0;
    const int k = widgetsHd() && stageGround(kHdScale).width ? kHdScale : 1;
    const Sprite& ground = stageGround(k);
    w = std::clamp(w, 16, 512) & ~1, h = std::clamp(h, 16, 512) & ~1;
    out.width = w * k, out.height = h * k, out.originX = out.width / 2, out.originY = out.height / 2;
    out.rgba.assign(size_t(out.width) * size_t(out.height) * 4, 255);
    if (ground.width == 512 * k)
        for (int y = 0; y < out.height; ++y)
            std::copy_n(&ground.rgba[(size_t(256 * k - out.originY + y) * size_t(ground.width) + size_t(256 * k - out.originX)) * 4], size_t(out.width) * 4,
                        &out.rgba[size_t(y) * size_t(out.width) * 4]);
    drawLayers(out, k, layers, time, since, owner, direction);
    return k;
}

// The layers at `time` onto `out` (k pixels per game pixel), which has the ground.
inline void drawLayers(Sprite& out, int k, const std::vector<EffectLayer>& layers, int time, int since, int owner, int direction) {
    for (const EffectLayer& l : layers) {
        if (!l.visible) continue;
        std::vector<std::array<int, 3>> shown;  // y, x, frame: the copies are at one height, and the game draws the lower one on top
        for (const EffectLayer& copy : copiesTo(l, direction)) {
            const int at = stardraft::effectCopyTime(l, copy, time, since), frame = stardraft::effectFrameAt(copy, at);
            if (frame < 0 || frame >= framesOf(l.image)) continue;
            int x = 0, y = 0;
            stardraft::effectPlaceAt(copy, at, x, y);
            shown.push_back({y, x, frame});
        }
        std::stable_sort(shown.begin(), shown.end(), [](const auto& a, const auto& b) { return a[0] < b[0]; });
        for (const auto& [y, x, frame] : shown) {
            const stardraft::EffectFrame f = frameTo(l, frame, direction);
            drawLook(out, k, l.image, f.frame, l.look, owner, x, y, f.mirrored);
        }
    }
}

// Small pictures of a frame, kept: `whole` has room for every frame of the image, at one size (the filmstrip).
struct Thumbs {
    std::map<std::tuple<int, int, int, int, int>, std::unique_ptr<draw::Bitmap>> made;
    std::tuple<int, bool, bool, const Editor*, int> madeFor{};
    draw::Bitmap& get(int image, int frame, EffectLook look, int owner, int px, bool whole) {
        const std::tuple<int, bool, bool, const Editor*, int> now{dataState().edits, widgetsHd(), shellState().carbot, shellState().ed.get(), owner};
        if (now != madeFor || made.size() > 600) made.clear(), madeFor = now;
        std::unique_ptr<draw::Bitmap>& b = made[{image, frame, int(look), px, whole}];
        if (b) return *b;
        b = std::make_unique<draw::Bitmap>();
        b->resize(px, px);
        b->opaque = true;
        std::fill_n(b->pixels(), size_t(px) * size_t(px), 0xFF504848u);
        const Grp* g = shellState().ed ? dataSprites().grp(image) : nullptr;
        if (g && frame >= 0 && size_t(frame) < g->frames.size()) {
            int l = 0, t = 0, r = 0, m = 0;
            bool any = false;
            const auto take = [&](const Grp::Frame& f) {
                if (!f.width || !f.height) return;
                const int x = int(f.x) - g->width / 2, y = int(f.y) - g->height / 2;
                l = any ? std::min(l, x) : x, t = any ? std::min(t, y) : y;
                r = any ? std::max(r, x + f.width) : x + f.width, m = any ? std::max(m, y + f.height) : y + f.height, any = true;
            };
            if (whole) for (const auto& f : g->frames) take(f);
            else take(g->frames[size_t(frame)]);
            const int k = widgetsHd() && hdFrame(image, frame).ok ? kHdScale : 1, side = std::max({24, r - l, m - t}) + 4;
            Sprite s;
            s.width = s.height = side * k;
            s.originX = (side / 2 - (l + r) / 2) * k, s.originY = (side / 2 - (t + m) / 2) * k;
            s.rgba.resize(size_t(s.width) * size_t(s.height) * 4);
            for (size_t i = 0; i < s.rgba.size(); i += 4) s.rgba[i] = 72, s.rgba[i + 1] = 72, s.rgba[i + 2] = 80, s.rgba[i + 3] = 255;
            drawLook(s, k, image, frame, look, owner, 0, 0);
            for (int y = 0; y < px; ++y)  // each pixel: the mean of what it covers
                for (int x = 0; x < px; ++x) {
                    const int x0 = x * s.width / px, x1 = std::max(x0 + 1, (x + 1) * s.width / px), y0 = y * s.height / px, y1 = std::max(y0 + 1, (y + 1) * s.height / px);
                    uint32_t sum[3] = {}, n = uint32_t((x1 - x0) * (y1 - y0));
                    for (int v = y0; v < y1; ++v)
                        for (int u = x0; u < x1; ++u)
                            for (int c = 0; c < 3; ++c) sum[c] += s.rgba[(size_t(v) * size_t(s.width) + size_t(u)) * 4 + size_t(c)];
                    b->pixels()[size_t(y) * size_t(px) + size_t(x)] = sum[0] / n | (sum[1] / n) << 8 | (sum[2] / n) << 16 | 0xFF000000u;
                }
        }
        b->changed();
        return *b;
    }
};
inline Thumbs gThumbs;
inline int gOwner = 7;  // the player whose color the pictures have (EffectPageView::refresh)
inline draw::Bitmap gStagePicture;
inline std::vector<draw::Bitmap> gCards;  // the ready-made effects
inline void release() {
    gThumbs.made.clear(), gStagePicture = draw::Bitmap();
    gCards.clear();
}

// A new layer of an image: an image that turns, or has one frame, is a still picture; else its frames play.
inline EffectLayer newLayer(int image, const std::vector<EffectLayer>& others, bool repeat) {
    EffectLayer l;
    l.image = image, l.length = std::max(48, stardraft::effectLength(others, {}, repeat));
    const int n = framesOf(image);
    if (n > 1 && !dataSprites().turns(image)) l.last = std::min(n, 24) - 1, l.length = (l.last + 1) * l.step;
    return l;
}

// The images to pick from: the ones that glow and play (explosions, spells, flames; not the lights of the buildings before
// image 213) first, then the others.
inline std::vector<ListPickItem> imageItems() {
    std::vector<ListPickItem> first, rest;
    for (ListPickItem& it : entryItems("images")) {
        const int image = std::atoi(it.value.c_str()), n = framesOf(image);
        if (!n) continue;  // (nothing to show)
        const bool glows = image >= 213 && n > 1 && !dataSprites().turns(image) && dataSprites().drawFunction(image) == 9;
        it.section = tr(glows ? L"Explosions and spells" : L"Other images");
        (glows ? first : rest).push_back(std::move(it));
    }
    first.insert(first.end(), std::make_move_iterator(rest.begin()), std::make_move_iterator(rest.end()));
    return first;
}
inline draw::Bitmap* imagePicture(const ListPickItem& it, int px) {
    const int image = std::atoi(it.value.c_str()), n = framesOf(image);
    return n ? &gThumbs.get(image, dataSprites().turns(image) ? std::min(3, n - 1) : n * 2 / 5, EffectLook::Original, gOwner, px, false) : nullptr;
}

// Another pattern of a layer, with that pattern's own copies and delay.
inline void takePattern(EffectLayer& l, EffectPattern p) {
    const auto& info = stardraft::effectPatterns()[size_t(p)];
    if (p == EffectPattern::None) l.size = EffectLayer{}.size, l.angle = 0;
    l.pattern = p, l.copies = info.copies, l.delay = info.delay;
    stardraft::fixEffectPattern(l);  // (an area has no angle)
}
// How many delays the last copy of a pattern waits.
inline int patternTurns(EffectLayer l) {
    l.delay = 1;
    return stardraft::effectCopies(l).back().start - l.start;
}
// A pattern as dots in a box: the copies light up as they start at `time` (-1: all of them are lit).
inline void drawPattern(draw::Canvas& c, draw::Rect box, EffectPattern p, draw::Color ink, draw::Color faint, int time) {
    EffectLayer l;
    l.x = l.y = 0, l.length = 10;
    takePattern(l, p), l.size = 1000;
    if (p == EffectPattern::Trail) l.angle = 45;
    const std::vector<EffectLayer> all = stardraft::effectCopies(l);
    int x0 = all[0].x, y0 = all[0].y, x1 = x0, y1 = y0;
    for (const EffectLayer& at : all) x0 = std::min(x0, at.x), x1 = std::max(x1, at.x), y0 = std::min(y0, at.y), y1 = std::max(y1, at.y);
    const float side = float(std::min(box.width(), box.height())), d = std::max(2.0f, side * (all.size() > 8 ? 0.1f : 0.13f)), f = (side * 0.84f - d) / float(std::max({1000, x1 - x0, y1 - y0}));
    const float mx = (box.left + box.right) / 2.0f, my = (box.top + box.bottom) / 2.0f;
    const int span = all.back().start + 14;
    for (const EffectLayer& at : all) {
        const bool lit = time < 0 || !l.delay || (time % span >= at.start && time % span < at.start + l.length);
        const float x = mx + (at.x - (x0 + x1) / 2.0f) * f, y = my + (at.y - (y0 + y1) / 2.0f) * f;
        c.smoothEllipse({x - d / 2, y - d / 2}, d, d, lit ? ink : faint);
    }
}
// The lines that a pattern's copies stand on, from the layer's place in game pixels (a trail: only the line to its handle).
inline std::vector<std::vector<std::pair<double, double>>> patternLines(const EffectLayer& l) {
    std::vector<std::vector<std::pair<double, double>>> out;
    const auto at = [&](double angle, double reach) {
        const double a = angle * 3.14159265358979323846 / 180;
        out.back().push_back({std::sin(a) * reach, -std::cos(a) * reach});
    };
    if (l.pattern == EffectPattern::Ring || l.pattern == EffectPattern::Fan) {
        const bool ring = l.pattern == EffectPattern::Ring;
        out.emplace_back();
        for (int a = ring ? 0 : -45; a <= (ring ? 360 : 45); a += 5) at(l.angle + a, l.size);
    } else if (l.pattern == EffectPattern::Cross) {
        for (int arm = 0; arm < 2; ++arm) out.emplace_back(), at(l.angle + arm * 90, l.size), at(l.angle + arm * 90 + 180, l.size);
    } else if (l.pattern == EffectPattern::Spiral) {
        out.emplace_back();
        for (int i = 0; i <= (l.copies - 1) * 6; ++i) at(l.angle + 7.5 * i, l.size * (i / 6.0 + 1) / l.copies);
    } else if (l.pattern == EffectPattern::Area) {
        const double s = l.size;
        out.push_back({{-s, -s}, {s, -s}, {s, s}, {-s, s}, {-s, -s}});
    }
    return out;
}
// A direction (0 to 31) as an arrow in a box.
inline void drawDirection(draw::Canvas& c, draw::Rect box, int direction, draw::Color ink, float width) {
    const float a = float(direction) * 3.14159265f / 16, s = std::sin(a), k = std::cos(a), r = std::min(box.width(), box.height()) * 0.32f;
    const float mx = (box.left + box.right) / 2.0f, my = (box.top + box.bottom) / 2.0f;
    const auto at = [&](float x, float y) { return draw::Canvas::PointF{mx + (x * k - y * s) * r, my + (x * s + y * k) * r}; };
    const draw::Canvas::PointF line[2] = {at(0, 1), at(0, -1)}, head[3] = {at(-0.55f, -0.4f), at(0, -1), at(0.55f, -0.4f)};
    c.smoothStroke(line, 2, false, ink, width), c.smoothStroke(head, 3, false, ink, width);
}

// "0.8": seconds with one decimal.
inline std::wstring seconds(int frames) {
    const int tenths = int(std::lround(frames * kFrameSeconds * 10));
    return std::to_wstring(tenths / 10) + L"." + std::to_wstring(tenths % 10);
}

}  // namespace effectpage
void releaseEffectPictures() { effectpage::release(); }

class EffectPageView final : public draw::View {
public:
    // What the page asks of the program: a list to pick an image from (at a point of the view), a menu, the name's field.
    std::function<bool(std::vector<ListPickItem>, const std::string& current, draw::Point at, std::string& picked)> pickImage;  // (with effectpage::imagePicture)
    std::function<void(draw::Point at, std::vector<stardraft::kit::MenuItem>)> showMenu;
    std::function<bool(const std::string& current, draw::Point at, std::string& picked)> pickSound;
    std::function<void(const std::string& sound)> playSound;

    EffectPageView() {
        for (int i = 0; i < kFields; ++i) {
            StripNumberField& f = fields_[i];
            add(f, {0, 0, 0, 0});
            f.setMaxLength(5);
            f.setAlignRight(true);
            f.setFilter([](wchar_t ch) { return (ch >= L'0' && ch <= L'9') || ch == L'-'; });
            f.onEnter = [this, i] { commit(i), fields_[i].model().selectAll(), fields_[i].invalidate(); };
            f.onFocusLost = [this, i] { commit(i); };
            f.onEscape = [this, i] { fields_[i].setText(std::to_wstring(fieldValue(i))), focus(); };
            f.onStep = [this, i](int d) {
                commit(i);
                if (i == 5) addCopies(d);
                else setField(i, fieldValue(i) + d);
                fields_[i].setText(std::to_wstring(fieldValue(i)));
                fields_[i].model().selectAll();
            };
        }
    }

    // The effect that is open (null: the project has none).
    static TriggerNode* effect() { return effectNamed(gEffectOpen).node; }
    // The set or the selection changed: another effect plays from its start.
    void refresh() {
        TriggerNode* n = effect();
        if (before_ && (!n || shownName_ != gEffectOpen || content(*n) != dragged_)) {  // (Undo in a drag: the drag ends as it is)
            before_.reset(), surface_.endGrab(), span_ = 0;
            if (host()) host()->capture(*this, false);
        }
        if (!n) return;
        if (shownName_ != gEffectOpen || shownProject_ != gTE.project) {
            shownName_ = gEffectOpen, shownProject_ = gTE.project;
            layer_ = std::max(0, int(n->variable.layers.size()) - 1), time_ = 0, strip_ = 0, down_ = 0, zoom_ = 0, facing_ = 0, playing_ = true, audible_ = false;
        }
        layer_ = std::clamp(layer_, 0, std::max(0, int(n->variable.layers.size()) - 1));
        if (shellState().ed) owner_ = effectpage::gOwner = stardraft::triggerEffectPlayer(stardraft::triggerMapInfo(*shellState().ed));
        layout();
        run();
        invalidate();
    }
    // For a snapshot: the effect stands still at `time` (-1: in its middle), with a layer selected.
    void hold(int time, int layer) {
        TriggerNode* n = effect();
        if (!n) return;
        playing_ = false, time_ = time >= 0 ? time : end() / 2;
        if (layer >= 0) layer_ = std::min(layer, std::max(0, int(n->variable.layers.size()) - 1));
        layout(), invalidate();
    }
    // A number being typed goes into its effect now (another tab, a Save).
    void commitTyping() {
        for (int i = 0; i < kFields; ++i)
            if (fields_[i].hasFocus()) commit(i);
    }
    std::string state() const {
        const TriggerNode* n = effect();
        if (!n) return "effect: none";
        std::string s = "effect " + n->name + (n->variable.effectRepeat ? " (repeats)" : "") + ", time " + std::to_string(time_) + (playing_ ? ", plays" : "") + ", layer " + std::to_string(layer_);
        for (const auto& l : n->variable.layers)
            s += "\n  image " + std::to_string(l.image) + " frames " + std::to_string(l.first) + "-" + std::to_string(l.last) + " step " + std::to_string(l.step) + " " + stardraft::effectLook(l.look).key +
                 " at " + std::to_string(l.x) + "," + std::to_string(l.y) + " moves " + std::to_string(l.moveX) + "," + std::to_string(l.moveY) + " from " + std::to_string(l.start) + " for " +
                 std::to_string(l.length) + (l.visible ? "" : " hidden") +
                 (l.pattern == effectpage::EffectPattern::None ? "" : std::string(" ") + stardraft::effectPatterns()[size_t(l.pattern)].key + " of " + std::to_string(l.copies) + " size " +
                                                                          std::to_string(l.size) + " angle " + std::to_string(l.angle) + " delay " + std::to_string(l.delay));
        for (const auto& x : n->variable.effectSounds) s += "\n  sound " + x.sound + " at " + std::to_string(x.start);
        if (facing_) s += "\n  direction " + std::to_string(facing_);
        return s;
    }

    void resized() override { layout(); }
    void paint(draw::Canvas& c) override {
        surface_.begin();
        c.fill({0, 0, width(), height()}, kBg);
        TriggerNode* n = effect();
        if (!n) return;
        const auto& layers = n->variable.layers;
        paintTitle(c, *n);
        std::vector<stardraft::EffectLayer> tried = layers;
        if (!before_ && !dialing_ && size_t(layer_) < tried.size())
            for (const Try& t : tries_)
                if (surface_.hot(t.r)) {
                    stardraft::EffectLayer& l = tried[size_t(layer_)];
                    if (t.pattern >= 0 && int(l.pattern) != t.pattern) effectpage::takePattern(l, stardraft::EffectPattern(t.pattern));
                    if (t.look >= 0) l.look = stardraft::EffectLook(t.look), keepFrames(l);
                }
        tries_.clear();
        if (layers.empty()) paintTemplates(c);
        else rows_.clear(), paintStage(c, tried), paintStrip(c, layers[size_t(layer_)]), paintTimeline(c, n->variable);
        paintSide(c, layers);
        surface_.paintFocus(c, *this);
    }

    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind == draw::MouseKind::Wheel) {
            if (stripRect_.contains(e.pt) && stripMost_ > 0) {
                strip_ = std::clamp(strip_ - int(draw::wheelDistance(e, float(scale(90)))) + (e.horizontal ? int(e.panX) : 0), 0, stripMost_);
                return invalidate(), true;
            }
            if (e.pt.x >= side_.left && downMost_ > 0) {
                down_ = std::clamp(down_ - int(draw::wheelDistance(e, float(scale(90)))), 0, downMost_);
                return layout(), invalidate(), true;
            }
            if (stage_.contains(e.pt) && zoom_ > 0) {
                zoom_ = std::clamp(zoom_ * std::pow(1.2f, e.wheel), leastZoom(), std::max(leastZoom(), 6.0f * scale(100) / 100));
                return invalidate(), true;
            }
            return false;
        }
        if (e.kind == draw::MouseKind::Down && e.button == 1) return menuAt(e.pt), true;
        if (e.kind == draw::MouseKind::Down && e.button == 0) press_ = e.pt, moved_ = false;
        releasing_ = e.kind == draw::MouseKind::Up;  // (the release gives the mouse back before it ends the drag)
        const bool used = surface_.mouse(*this, e);
        releasing_ = false;
        if (used && e.kind == draw::MouseKind::Move) invalidate();
        return used;
    }
    void captureLost() override {
        if (releasing_) return;
        surface_.endGrab(), span_ = 0, dialing_ = false;
        if (!before_) return invalidate();
        if (TriggerNode* n = effect()) setContent(*n, *before_), trigWriteLater();  // (the drag can be in the file by now)
        before_.reset(), layout(), invalidate();
    }
    draw::Cursor cursor(draw::Point p) override { return surface_.cursor(p); }
    bool hoverTip() const override { return true; }
    std::wstring tip(draw::Point p) override { return surface_.tip(p); }
    std::wstring feedbackName(draw::Point p) override { return surface_.feedbackName(p); }
    bool sameItem(draw::Point a, draw::Point b) const override { return surface_.sameItem(a, b); }
    bool focusable() const override { return true; }
    void focusChanged(bool) override { invalidate(); }
    void tabbedTo(bool back) override { surface_.tabbedTo(*this, back); }
    bool tabWithin(bool back) override { return surface_.tabWithin(*this, back); }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down) return false;
        using draw::Key;
        if (e.key == Key::Escape && before_) {
            captureLost();
            if (host()) host()->capture(*this, false);
            return true;
        }
        if (before_) return true;  // (no other change while a drag goes on)
        if (surface_.focus.keys && surface_.key(*this, e)) return true;
        for (const StripNumberField& f : fields_)
            if (f.hasFocus()) return false;  // (a digit that a field does not use as a key comes here too)
        const TriggerNode* n = effect();
        if (!n || n->variable.layers.empty() || (e.mods & ~unsigned(draw::kShift))) return false;
        const int d = e.mods & draw::kShift ? 8 : 1;
        if (!e.mods && e.numberRow >= 1 && e.numberRow <= 10) {
            const int k = e.numberRow % 10;
            if (k < int(stardraft::effectPatterns().size())) setPattern(stardraft::effectPatterns()[size_t(k)].pattern);
            return true;
        }
        switch (e.key) {
        case Key::Space: play(!playing_); return true;
        case Key::Delete: removeLayer(layer_); return true;
        case Key::Left: nudge(-d, 0); return true;
        case Key::Right: nudge(d, 0); return true;
        case Key::Up: nudge(0, -d); return true;
        case Key::Down: nudge(0, d); return true;
        case Key('S'): addSound({(stage_.left + stage_.right) / 2, stage_.bottom}, time_); return true;
        case Key::Comma: turnTo(facing_ - 4); return true;
        case Key::Period: turnTo(facing_ + 4); return true;
        case Key::Plus:  // (keys that every layout has without AltGr; = is the + of a US keyboard without Shift)
        case Key::Equals: addCopies(1); return true;
        case Key::Minus: addCopies(-1); return true;
        default: return false;
        }
    }

private:
    // The page's measures at 100 %: the title's height, a heading of the right side with its gap, a row of number fields, a
    // row of colors, and the pattern's part (heading, tiles, dots, fields).
    static constexpr int kTop = 40, kHead = 28, kFieldRow = 28, kColors = 30, kTiles = 36, kPatternH = kHead + kTiles + 4 + 16 + 4 + kFieldRow + 6;
    static constexpr int kFields = 7;  // X, Y, Move X, Move Y, Frame time, Copies, Delay
    kitui::Surface surface_;
    StripNumberField fields_[kFields];
    std::string shownName_, fieldsFor_;
    const void *shownProject_ = nullptr, *fieldsProject_ = nullptr;
    int layer_ = 0, fieldsLayer_ = 0, owner_ = 7;
    int time_ = 0, rounds_ = 0;  // the game frame that the stage shows, and how often the effect began again
    bool playing_ = true, ticking_ = false;
    uint64_t last_ = 0;
    float zoom_ = 0;     // pixels per game pixel (0: to fit, at the next paint)
    int strip_ = 0, stripMost_ = 0;
    int down_ = 0, downMost_ = 0;  // how far the right side is scrolled (a small window)
    draw::Rect stage_, stripRect_, time0_, side_;
    struct Try {
        draw::Rect r;
        int pattern = -1, look = -1;
    };
    std::vector<Try> tries_;  // the colors and the patterns of the last paint: the stage shows the one under the mouse
    bool dialing_ = false;    // the preview's dial is dragged
    std::vector<std::pair<draw::Rect, int>> rows_;  // the rows and bars of a layer (a right click)
    draw::Point press_{};
    bool moved_ = false, releasing_ = false;
    int span_ = 0;       // the timeline's length while a bar is dragged
    int grabbed_ = 0;    // a frame of the filmstrip where a range starts
    struct Content {
        std::vector<stardraft::EffectLayer> layers;
        std::vector<stardraft::EffectSound> sounds;
        bool operator==(const Content&) const = default;
    };
    static Content content(const TriggerNode& n) { return {n.variable.layers, n.variable.effectSounds}; }
    static void setContent(TriggerNode& n, const Content& c) { n.variable.layers = c.layers, n.variable.effectSounds = c.sounds; }
    std::optional<Content> before_;  // the layers and sounds as a drag found them
    Content dragged_;                // and as it left them: other ones are another effect, or an undo
    int facing_ = 0;                 // the direction that the stage shows, 0 to 31 (a preview: not in the project)
    bool audible_ = false;           // the user pressed Play: the sounds play too
    std::vector<std::pair<draw::Rect, int>> marks_;  // the sounds on the timeline
    int timeLeft_ = 0;               // where its time 0 is, and the pixels of a game frame
    float timeScale_ = 1;

    // --- Changes ----------------------------------------------------------------------------------------------------
    bool locked() {
        if (!collabTriggersLocked()) return false;
        return setMessage(collabTriggersNotice()), true;
    }
    // One change: saved, checked, one undo step.
    void change(const std::function<void(TriggerVariable&)>& fn) {
        TriggerNode* n = effect();
        if (!n || locked()) return;
        fn(n->variable);
        layer_ = std::clamp(layer_, 0, std::max(0, int(n->variable.layers.size()) - 1));
        trigChanged();
        layout(), run(), invalidate();
    }
    void changeLayer(const std::function<void(stardraft::EffectLayer&)>& fn) {
        change([&](TriggerVariable& v) {
            if (size_t(layer_) < v.layers.size()) fn(v.layers[size_t(layer_)]);
        });
    }
    // A drag: the layer follows the mouse, and the release saves it. `fn` gets the layer as the drag found it.
    void dragLayer(draw::Point p, const std::function<void(stardraft::EffectLayer&, int dx, int dy)>& fn) {
        drag(p, [&](TriggerVariable& v, int dx, int dy) {
            if (size_t(layer_) < v.layers.size()) fn(v.layers[size_t(layer_)], dx, dy);
        });
    }
    void drag(draw::Point p, const std::function<void(TriggerVariable&, int dx, int dy)>& fn) {
        TriggerNode* n = effect();
        if (!n) return;
        if (!moved_ && std::abs(p.x - press_.x) + std::abs(p.y - press_.y) <= scale(3)) return;
        if (!before_) {
            if (locked()) return;
            before_ = content(*n);
        }
        moved_ = true;
        setContent(*n, *before_);
        fn(n->variable, p.x - press_.x, p.y - press_.y);
        dragged_ = content(*n);
        layout(), invalidate();
    }
    void drop() {
        span_ = 0;
        if (!before_) return;
        const TriggerNode* n = effect();
        const bool changed = n && content(*n) != *before_;
        before_.reset();
        if (changed) trigChanged();
        layout(), run(), invalidate();
    }
    void nudge(int sx, int sy) {
        const auto [gx, gy] = made(sx, sy);
        const int dx = int(std::lround(gx)), dy = int(std::lround(gy));
        changeLayer([&](stardraft::EffectLayer& l) { l.x = std::clamp(l.x + dx, -2048, 2048), l.y = std::clamp(l.y + dy, -2048, 2048); });
    }
    void select(int layer) {
        const TriggerNode* n = effect();
        if (layer == layer_ || !n || size_t(layer) >= n->variable.layers.size()) return;
        layer_ = layer, strip_ = 0;
        layout(), invalidate();
    }
    void setPattern(stardraft::EffectPattern p) {
        const TriggerNode* n = effect();
        if (!n || size_t(layer_) >= n->variable.layers.size() || n->variable.layers[size_t(layer_)].pattern == p) return;
        zoom_ = 0;
        changeLayer([&](stardraft::EffectLayer& l) { effectpage::takePattern(l, p); });
    }
    // One copy more or less (a cross: one more or less on each arm).
    void addCopies(int d) {
        changeLayer([&](stardraft::EffectLayer& l) {
            if (l.pattern == stardraft::EffectPattern::None) return;
            l.copies = std::max(2, l.copies + d * (l.pattern == stardraft::EffectPattern::Cross ? 4 : 1));
            stardraft::fixEffectPattern(l);
        });
    }
    // The stage shows the effect turned: a place or a way as the effect is made, from one on the stage in game pixels.
    std::pair<double, double> made(double x, double y) const {
        const double a = facing_ * 3.14159265358979323846 / 16, s = std::sin(a), c = std::cos(a);
        return {x * c + y * s, y * c - x * s};
    }
    // And a point of the effect on the stage.
    draw::Point onStage(double x, double y) const {
        const double a = facing_ * 3.14159265358979323846 / 16, s = std::sin(a), c = std::cos(a);
        return {middle().x + int(std::lround((x * c - y * s) * zoom_)), middle().y + int(std::lround((x * s + y * c) * zoom_))};
    }
    void turnTo(int direction) { facing_ = direction & 31, invalidate(); }
    void addSound(draw::Point at, int time) {
        const TriggerNode* n = effect();
        std::string picked;
        if (!n || locked() || n->variable.effectSounds.size() >= size_t(stardraft::kEffectSounds) || !pickSound || !pickSound("", at, picked) || picked.empty()) return;
        change([&](TriggerVariable& v) { v.effectSounds.push_back({picked, std::clamp(time, 0, stardraft::kEffectMaxFrames - 1)}); });
    }
    void changeSound(int i, draw::Point at) {
        const TriggerNode* n = effect();
        if (!n || locked() || size_t(i) >= n->variable.effectSounds.size() || !pickSound) return;
        const std::string was = n->variable.effectSounds[size_t(i)].sound;
        std::string picked;
        if (!pickSound(was, at, picked) || picked.empty() || picked == was) return;
        change([&](TriggerVariable& v) { if (size_t(i) < v.effectSounds.size()) v.effectSounds[size_t(i)].sound = picked; });
    }
    void hear(int i) {
        const TriggerNode* n = effect();
        if (n && size_t(i) < n->variable.effectSounds.size() && playSound) playSound(n->variable.effectSounds[size_t(i)].sound);
    }
    void hearAt(int time) {
        const TriggerNode* n = effect();
        for (int i = 0; n && audible_ && i < int(n->variable.effectSounds.size()); ++i)
            if (n->variable.effectSounds[size_t(i)].start == time) hear(i);
    }
    // A menu's item that opens a list: after the menu closed (it would stay behind the list).
    void later(std::function<void()> fn) {
        if (host()) host()->timer(1, std::move(fn));
    }
    void removeLayer(int k) {
        change([&](TriggerVariable& v) {
            if (size_t(k) < v.layers.size()) v.layers.erase(v.layers.begin() + k);
        });
    }
    void addImage(draw::Rect at) {
        std::string picked;
        const TriggerNode* n = effect();
        if (!n || locked() || !pickImage(effectpage::imageItems(), "", {at.left, at.bottom}, picked) || picked.empty()) return;
        change([&](TriggerVariable& v) {
            if (v.layers.size() >= size_t(stardraft::kEffectLayers)) return;
            v.layers.push_back(effectpage::newLayer(std::atoi(picked.c_str()), v.layers, v.effectRepeat));
            layer_ = int(v.layers.size()) - 1, strip_ = 0;
        });
    }
    void changeImage(draw::Point at) {
        std::string picked;
        const TriggerNode* n = effect();
        if (!n || locked() || size_t(layer_) >= n->variable.layers.size()) return;
        const std::string was = std::to_string(n->variable.layers[size_t(layer_)].image);
        if (!pickImage(effectpage::imageItems(), was, at, picked) || picked.empty() || picked == was) return;
        changeLayer([&](stardraft::EffectLayer& l) {
            const stardraft::EffectLayer fresh = effectpage::newLayer(std::atoi(picked.c_str()), {}, false);
            l.image = fresh.image, l.first = fresh.first, l.last = fresh.last;
            keepFrames(l);
            strip_ = 0;
        });
    }
    // A flat color has only the first frames of an image (stardraft::kEffectFlatFrames).
    static int usable(const stardraft::EffectLayer& l) {
        const int n = effectpage::framesOf(l.image);
        return stardraft::effectLook(l.look).color >= 0 ? std::min(n, stardraft::kEffectFlatFrames) : n;
    }
    static void keepFrames(stardraft::EffectLayer& l) {
        const int most = std::max(0, usable(l) - 1);
        l.first = std::min(l.first, most), l.last = std::clamp(l.last, l.first, most);
    }
    int fieldValue(int i) const {
        const TriggerNode* n = effect();
        if (!n || size_t(layer_) >= n->variable.layers.size()) return 0;
        const stardraft::EffectLayer& l = n->variable.layers[size_t(layer_)];
        return i == 0 ? l.x : i == 1 ? l.y : i == 2 ? l.moveX : i == 3 ? l.moveY : i == 4 ? l.step : i == 5 ? l.copies : l.delay;
    }
    void setField(int i, int v) {
        if (v == fieldValue(i)) return;
        changeLayer([&](stardraft::EffectLayer& l) {
            if (i == 4) l.step = std::clamp(v, 1, 240);
            else if (i > 4) (i == 5 ? l.copies : l.delay) = v, stardraft::fixEffectPattern(l);
            else (i == 0 ? l.x : i == 1 ? l.y : i == 2 ? l.moveX : l.moveY) = std::clamp(v, -2048, 2048);
        });
    }
    void commit(int i) {
        if (fieldsProject_ != gTE.project || fieldsFor_ != gEffectOpen || fieldsLayer_ != layer_ || !effect()) return;
        const std::wstring& t = fields_[i].text();
        if (t.empty() || t == L"-") return fields_[i].setText(std::to_wstring(fieldValue(i)));
        setField(i, int(std::wcstol(t.c_str(), nullptr, 10)));
        fields_[i].setText(std::to_wstring(fieldValue(i)));
    }

    // --- Time ---------------------------------------------------------------------------------------------------------
    void play(bool on) {
        playing_ = audible_ = on;
        if (on && time_ >= end()) time_ = 0;
        if (on) hearAt(time_);
        else if (playSound) playSound("");
        run(), invalidate();
    }
    int end() const {
        const TriggerNode* n = effect();
        return n ? stardraft::effectLength(n->variable.layers, n->variable.effectSounds, n->variable.effectRepeat) : 0;
    }
    // The frames since the effect began, over its repeats (-1: it does not repeat).
    int since() const {
        const TriggerNode* n = effect();
        return n && n->variable.effectRepeat ? rounds_ * std::max(1, end()) + time_ : -1;
    }
    // One timer runs while the page shows something that moves. An effect that does not repeat plays again after a pause.
    void run() {
        if (ticking_ || !playing_ || !shown() || !host()) return;
        ticking_ = true, last_ = dataTickMs();
        host()->timer(20, [this] { tick(); });
    }
    void tick() {
        ticking_ = false;
        const TriggerNode* n = effect();
        if (!shown() || !n) audible_ = false;  // (the user left the page: it opens again without sounds)
        if (!playing_ || !shown() || !host() || !n) return;
        const uint64_t now = dataTickMs();
        if (now - last_ > 500) last_ = now - 42;
        const uint64_t was = last_;
        const int length = n->variable.layers.empty() ? 1 << 20 : std::max(1, end()) + (n->variable.effectRepeat ? 0 : 14);
        for (; now >= last_ + 42; last_ += 42) {
            if (++time_ >= length) time_ = 0, rounds_ = (rounds_ + 1) % 4096;
            hearAt(time_);
        }
        if (last_ != was) invalidate();
        ticking_ = true;
        host()->timer(20, [this] { tick(); });
    }

    // --- Layout -------------------------------------------------------------------------------------------------------
    int barH() const {
        const TriggerNode* n = effect();
        const int k = n && !n->variable.layers.empty() ? int(n->variable.layers.size()) + !n->variable.effectSounds.empty() : 0;  // (the sounds: one row)
        return k ? std::clamp((height() / 3 - scale(34)) / k, scale(18), scale(22)) : 0;
    }
    static bool shows(const stardraft::EffectLayer& l, int field) {
        return field < 4 || (field == 4 ? l.last > l.first : l.pattern != stardraft::EffectPattern::None);
    }
    // The pattern's part of the right side: its tiles, the copies as dots, two fields. Only for a layer that has one.
    int patternH() const {
        const TriggerNode* n = effect();
        return n && size_t(layer_) < n->variable.layers.size() && n->variable.layers[size_t(layer_)].pattern != stardraft::EffectPattern::None ? scale(kPatternH) : 0;
    }
    int sideRowH() const {
        const TriggerNode* n = effect();
        const int k = std::max(1, n ? int(n->variable.layers.size()) : 0);
        const int more = n && size_t(layer_) < n->variable.layers.size() && shows(n->variable.layers[size_t(layer_)], 4) ? scale(kFieldRow) : 0;
        return std::clamp((height() - scale(kTop + 3 * kHead + 2 * kFieldRow + kColors + 28) - more - patternH()) / k, scale(24), scale(30));
    }
    void layout() {
        tries_.clear();  // (the tiles can be at other places now)
        const TriggerNode* n = effect();
        if (!n || width() <= 0) return;
        const int k = int(n->variable.layers.size()), pad = scale(12);
        const int sideW = std::clamp(width() * 27 / 100, scale(230), scale(300));
        side_ = {std::max(pad, width() - sideW - scale(12)), scale(kTop), width() - scale(12), height()};
        int fields = 0;
        for (int i = 0; k && i < 5; ++i) fields += shows(n->variable.layers[size_t(layer_)], i);
        downMost_ = k ? std::max(0, fieldsTop(k) + (fields + 1) / 2 * scale(kFieldRow) + scale(4) - height()) : 0;
        down_ = std::clamp(down_, 0, downMost_), side_.top -= down_;
        const int left = pad, right = side_.left - scale(12);
        const int timeH = k ? scale(34) + barH() * (k + !n->variable.effectSounds.empty()) + scale(6) : 0;
        time0_ = {left, height() - timeH, right, height()};
        stripRect_ = {left + scale(52), time0_.top - scale(56), right, time0_.top - scale(9)};
        stage_ = {left, scale(kTop), right, k ? stripRect_.top - scale(8) : height() - scale(12)};
        // The number fields: under the layers and the colors (paintSide draws their labels).
        const bool one = k > 0;
        const int y = fieldsTop(k), col = (side_.right - side_.left) / 2, fw = scale(col < scale(130) ? 44 : 56);
        for (int i = 0, at = 0; i < kFields; ++i) {
            const bool on = one && shows(n->variable.layers[size_t(layer_)], i);
            if (i == 5) at = 0;  // (Copies and Delay: under the patterns)
            const int fy = (i > 4 ? patternTop(k) + scale(kHead + kTiles + 24) : y) + (at / 2) * scale(kFieldRow), fr = at % 2 ? side_.right : side_.left + col - scale(12);
            fields_[i].setFrame({fr - fw, fy, fr, fy + scale(stardraft::kit::kFieldH)});
            fields_[i].setVisible(on && fy >= scale(kTop - 6));  // (not over the title)
            at += on;
            const bool same = fieldsProject_ == gTE.project && fieldsFor_ == gEffectOpen && fieldsLayer_ == layer_;
            if (one && (!same || !fields_[i].hasFocus())) fields_[i].setText(std::to_wstring(fieldValue(i)));
        }
        fieldsProject_ = gTE.project, fieldsFor_ = gEffectOpen, fieldsLayer_ = layer_;
    }
    int colorsTop(int k) const { return side_.top + scale(kHead) + sideRowH() * k + scale(10); }
    int patternTop(int k) const { return colorsTop(k) + scale(kHead + kColors + 10); }
    int fieldsTop(int k) const { return patternTop(k) + patternH() + scale(kHead); }
    float leastZoom() const { return std::max(stage_.width() / 510.0f, stage_.height() / 510.0f); }

    // --- The parts ----------------------------------------------------------------------------------------------------
    void paintTitle(draw::Canvas& c, const TriggerNode& n) {
        const int sprites = stardraft::effectPieces(n.variable.layers, stardraft::effectShowsInDirection(gTE.set.roots, n.name) ? stardraft::EffectTurns(effectpage::turnFrames) : stardraft::EffectTurns{});
        std::wstring cost;
        if (sprites) cost = std::to_wstring(sprites) + tr(sprites == 1 ? L" sprite" : L" sprites");
        const int w = c.measure(cost);
        const draw::Rect cr{width() - scale(12) - w, scale(7), width() - scale(12), scale(33)};
        c.text(cr, cost, kDim, draw::kMiddle);
        if (sprites) surface_.add({cr, nullptr, nullptr, tr(L"Part of the game's 2500 sprites that the effect uses"), draw::Cursor::Arrow});
        const auto t = kitpaint::drawTitle(c, scale(12), scale(7), cr.left - scale(20), {}, false, UiIcon{}, widen(n.name), L"", false);
        int x = t.textRight + scale(16);
        for (const auto& i : gTE.issues) {
            if (i.node != &n) continue;
            const bool bad = i.level == TriggerIssue::Level::Error;
            if (n.variable.layers.empty() && !bad) continue;  // (a new effect: the page itself says what to do)
            const draw::Rect r{x, scale(7), cr.left - scale(20), scale(33)};
            const std::wstring text = trMessage(i.message);
            c.icon({r.left, r.top + scale(5), r.left + scale(16), r.top + scale(21)}, int(bad ? UiIcon::Error : UiIcon::Warning), bad ? kBad : kTrigAmber, scale(16));
            c.text({r.left + scale(22), r.top, r.right, r.bottom}, text, bad ? kBad : kTrigAmber, draw::kMiddle | draw::kEllipsis);
            surface_.add({r, nullptr, nullptr, text, draw::Cursor::Arrow});
            break;
        }
    }

    // An effect with no layer: the ready-made ones, playing. A click takes one.
    void paintTemplates(draw::Canvas& c) {
        const auto& all = stardraft::effectTemplates();
        const int n = int(all.size()), gap = scale(12), least = stage_.width() > scale(560) ? 3 : 2;
        int cols = least, w = 0, h = 0;
        for (int k = least; k <= n; ++k) {  // (a low page: more columns, so that all of them show)
            const int rows = (n + k - 1) / k, kw = std::min(scale(240), (stage_.width() - gap * (k - 1)) / k), kh = std::min(kw * 3 / 4, (stage_.height() - gap * (rows - 1)) / rows - scale(28));
            if (kh > h) cols = k, w = kw, h = kh;
            if (h >= scale(84)) break;
        }
        if (h < scale(16)) return;
        effectpage::gCards.resize(all.size());
        for (int i = 0; i < n; ++i) {
            const auto& t = all[size_t(i)];
            const int x = stage_.left + (i % cols) * (w + gap), y = stage_.top + (i / cols) * (h + scale(28) + gap);
            const draw::Rect r{x, y, x + w, y + h + scale(28)}, pic{x, y, x + w, y + h};
            const float zoom = std::clamp(w * 0.5f / effectpage::reach(t.layers), float(scale(70)) / 100, float(scale(140)) / 100);
            static Sprite s;
            const int length = std::max(1, stardraft::effectLength(t.layers, {}, t.repeat)) + (t.repeat ? 0 : 14);
            const int k = effectpage::picture(t.layers, playing_ ? time_ % length : length / 3, t.repeat ? (playing_ ? time_ : length / 3) : -1, owner_, int(w / zoom), int(h / zoom), s);
            if (k) datapics::spriteToBitmap(s, effectpage::gCards[i]), c.bitmap(effectpage::gCards[i], {0, 0, s.width, s.height}, pic, k > 1);
            else c.fill(pic, kPanel);
            kitpaint::drawBox(c, r, draw::kNone, surface_.hot(r) ? kAccent : kBorder);
            c.text({x + scale(10), pic.bottom, r.right - scale(10), r.bottom}, tr(widen(t.name)), surface_.hot(r) ? kText : kDim, draw::kMiddle | draw::kEllipsis);
            surface_.add({r, nullptr, [this, &t] {
                              change([&](TriggerVariable& v) { v.layers = t.layers, v.effectRepeat = t.repeat, layer_ = int(t.layers.size()) - 1; });
                              time_ = 0, zoom_ = 0, play(true);
                          }, L"", draw::Cursor::Hand, nullptr, tr(widen(t.name))});
        }
    }

    // The place of a layer's frame on the stage, at the time shown (else its first frame, where it starts).
    draw::Rect layerRect(const stardraft::EffectLayer& l, bool& shows) const {
        shows = false;
        draw::Rect all{};
        for (const stardraft::EffectLayer& copy : effectpage::copiesTo(l, facing_)) {  // (a pattern: round the copies that show)
            const int at = stardraft::effectCopyTime(l, copy, time_, since()), frame = l.visible ? stardraft::effectFrameAt(copy, at) : -1;
            if (frame < 0) continue;
            int x = 0, y = 0;
            stardraft::effectPlaceAt(copy, at, x, y);
            const stardraft::EffectFrame f = effectpage::frameTo(l, frame, facing_);
            const draw::Rect r = frameRect(l.image, f.frame, x, y, f.mirrored);
            all = shows ? draw::Rect{std::min(all.left, r.left), std::min(all.top, r.top), std::max(all.right, r.right), std::max(all.bottom, r.bottom)} : r;
            shows = true;
        }
        if (shows) return all;
        int x = l.x, y = l.y;
        stardraft::effectTurn(facing_, x, y);
        const stardraft::EffectFrame f = effectpage::frameTo(l, l.first, facing_);
        return frameRect(l.image, f.frame, x, y, f.mirrored);
    }
    draw::Rect frameRect(int image, int frame, int x, int y, bool flip) const {
        const LookRect r = sdFrameRect(dataSprites(), image, frame, flip, Sprite{}, x, y);
        const auto at = [&](int gx, int gy) { return draw::Point{middle().x + int(std::lround(gx * zoom_)), middle().y + int(std::lround(gy * zoom_))}; };
        const draw::Point a = at(r.x, r.y), b = at(r.x + r.w, r.y + r.h);
        return {a.x, a.y, b.x, b.y};
    }
    draw::Point middle() const { return {(stage_.left + stage_.right) / 2, (stage_.top + stage_.bottom) / 2}; }
    // The top layer with a pixel at a point of the stage (-1: none).
    int layerAt(draw::Point p) const {
        const TriggerNode* n = effect();
        if (!n || zoom_ <= 0) return -1;
        for (int k = int(n->variable.layers.size()) - 1; k >= 0; --k)
            if (layerHas(k, p)) return k;
        return -1;
    }
    bool layerHas(int k, draw::Point p) const {
        const TriggerNode* n = effect();
        if (!n || size_t(k) >= n->variable.layers.size() || zoom_ <= 0) return false;
        const stardraft::EffectLayer& l = n->variable.layers[size_t(k)];
        const Grp* g = l.visible ? dataSprites().grp(l.image) : nullptr;
        if (!g) return false;
        for (const stardraft::EffectLayer& copy : effectpage::copiesTo(l, facing_)) {
            const int at = stardraft::effectCopyTime(l, copy, time_, since()), plain = stardraft::effectFrameAt(copy, at);
            const auto [frame, flip] = effectpage::frameTo(l, plain, facing_);
            if (plain < 0 || size_t(frame) >= g->frames.size()) continue;
            int gx = 0, gy = 0;
            stardraft::effectPlaceAt(copy, at, gx, gy);
            const draw::Rect r = frameRect(l.image, frame, gx, gy, flip);
            if (!r.contains(p)) continue;
            const Grp::Frame& f = g->frames[size_t(frame)];
            const int left = int((p.x - r.left) / zoom_), x = flip ? f.width - 1 - left : left, y = int((p.y - r.top) / zoom_);
            if (x >= 0 && x < f.width && y < f.height && f.pixels[size_t(y) * f.width + size_t(x)]) return true;
        }
        return false;
    }
    void paintStage(draw::Canvas& c, const std::vector<stardraft::EffectLayer>& layers) {
        if (stage_.width() < scale(40) || stage_.height() < scale(40)) return;
        if (zoom_ <= 0) {  // to fit: every layer from its start to its end
            zoom_ = std::min(float(scale(300)) / 100, std::min(stage_.width(), stage_.height()) * 0.42f / effectpage::reach(layers));
        }
        zoom_ = std::max(zoom_, leastZoom());
        static Sprite s;
        const int gw = int(std::ceil(stage_.width() / zoom_)) + 2, gh = int(std::ceil(stage_.height() / zoom_)) + 2;
        const int k = effectpage::picture(layers, time_, since(), owner_, gw, gh, s, facing_);
        c.pushClip(stage_);
        c.fill(stage_, kPanel);
        const draw::Point m = middle();
        if (k) {
            datapics::spriteToBitmap(s, effectpage::gStagePicture);
            const int w = int(std::lround(s.width * zoom_ / k)), h = int(std::lround(s.height * zoom_ / k));
            c.bitmap(effectpage::gStagePicture, {0, 0, s.width, s.height}, {m.x - w / 2, m.y - h / 2, m.x - w / 2 + w, m.y - h / 2 + h}, k > 1);
        }
        const int arm = scale(6);  // the effect's place: the middle of the location that the trigger names
        c.line(m.x - arm, m.y, m.x + arm + 1, m.y, draw::rgb(255, 255, 255));
        c.line(m.x, m.y - arm, m.x, m.y + arm + 1, draw::rgb(255, 255, 255));
        const stardraft::EffectLayer& l = layers[size_t(layer_)];
        bool shows = false;
        const draw::Rect r = layerRect(l, shows);
        surface_.add({stage_, [this](draw::Point p) {
                          if (!moved_ && !layerHas(layer_, press_))  // (the selected layer first, also under another one)
                              if (const int k = layerAt(press_); k >= 0) select(k);
                          dragLayer(p, [this](stardraft::EffectLayer& at, int dx, int dy) {
                              const auto [gx, gy] = made(dx / zoom_, dy / zoom_);
                              at.x = std::clamp(at.x + int(std::lround(gx)), -2048, 2048), at.y = std::clamp(at.y + int(std::lround(gy)), -2048, 2048);
                          });
                      },
                      [this] {
                          if (const int k = layerAt(press_); k >= 0) select(k);
                      }, L"", draw::Cursor::SizeAll, [this] { drop(); }, tr(L"Effect")});
        const draw::Point from = onStage(l.x, l.y);
        const bool moves = l.moveX || l.moveY;
        const draw::Point to = moves ? onStage(l.x + l.moveX, l.y + l.moveY)
                                     : draw::Point{r.right + scale(18), r.top - scale(4)};
        c.frame(r, kAccent, 1, shows ? draw::LineStyle::Solid : draw::LineStyle::Dash);
        if (moves) c.line(from.x, from.y, to.x, to.y, kAccent, std::max(1, scale(1)), draw::LineStyle::Dash);
        const int half = scale(8);
        const draw::Rect knob{to.x - half, to.y - half, to.x + half, to.y + half};
        c.ellipse(knob, surface_.hot(knob) ? kAccentBright : kAccent, draw::rgb(0, 0, 0));
        c.icon({to.x - scale(6), to.y - scale(6), to.x + scale(6), to.y + scale(6)}, int(UiIcon::MoveAll), draw::rgb(0, 0, 0), scale(12));
        surface_.add({knob, [this](draw::Point p) {
                          dragLayer(p, [&](stardraft::EffectLayer& at, int, int) {
                              const auto [gx, gy] = made((p.x - middle().x) / zoom_, (p.y - middle().y) / zoom_);
                              at.moveX = std::clamp(int(std::lround(gx)) - at.x, -2048, 2048);
                              at.moveY = std::clamp(int(std::lround(gy)) - at.y, -2048, 2048);
                          });
                      },
                      nullptr, tr(L"End point of the movement"), draw::Cursor::SizeAll, [this] { drop(); }});
        if (l.pattern != stardraft::EffectPattern::None) {  // how far the pattern reaches, and its direction
            const double a = l.angle * 3.14159265358979323846 / 180;
            const draw::Point end = onStage(l.x + std::sin(a) * l.size, l.y - std::cos(a) * l.size);
            // Past the stage's edge the handle waits at the edge, and a drag goes on from the real size.
            const draw::Point tip{std::clamp(end.x, stage_.left + half, stage_.right - half), std::clamp(end.y, stage_.top + half, stage_.bottom - half)};
            c.line(from.x, from.y, end.x, end.y, effectpage::kOnStage, std::max(1, scale(1)));
            // Its shape, and a dot for each copy: a full one while the copy shows.
            for (const auto& line : effectpage::patternLines(l)) {
                std::vector<draw::Canvas::PointF> pts;
                for (const auto& [x, y] : line) {
                    const draw::Point at = onStage(l.x + x, l.y + y);
                    pts.push_back({float(at.x), float(at.y)});
                }
                c.smoothStroke(pts.data(), int(pts.size()), false, effectpage::kOnStage, float(std::max(1, scale(1))));
            }
            for (const stardraft::EffectLayer& copy : stardraft::effectCopies(l)) {
                const draw::Point at = onStage(copy.x, copy.y);
                const int d = scale(3);
                c.ellipse({at.x - d, at.y - d, at.x + d + 1, at.y + d + 1}, stardraft::effectFrameAt(copy, stardraft::effectCopyTime(l, copy, time_, since())) >= 0 ? effectpage::kOnStage : draw::rgb(40, 40, 44), effectpage::kOnStage);
            }
            const draw::Rect grip{tip.x - half, tip.y - half, tip.x + half, tip.y + half};
            c.ellipse(grip, effectpage::kOnStage, surface_.hot(grip) ? draw::rgb(255, 255, 255) : draw::rgb(0, 0, 0));
            surface_.add({grip, [this](draw::Point p) {
                              dragLayer(p, [&](stardraft::EffectLayer& at, int mx, int my) {
                                  const auto [gx, gy] = made(mx / zoom_, my / zoom_);
                                  const double was = at.angle * 3.14159265358979323846 / 180, dx = std::sin(was) * at.size + gx, dy = gy - std::cos(was) * at.size;
                                  at.size = int(std::lround(at.pattern == stardraft::EffectPattern::Area ? std::max(std::abs(dx), std::abs(dy)) : std::hypot(dx, dy))), at.angle = int(std::lround(std::atan2(dx, -dy) * 180 / 3.14159265358979323846));
                                  if (const int straight = int(std::lround(at.angle / 45.0)) * 45; std::abs(at.angle - straight) <= 4) at.angle = straight;
                                  stardraft::fixEffectPattern(at);
                              });
                          },
                          nullptr, tr(L"Pattern size and direction"), draw::Cursor::SizeAll, [this] { drop(); }});
        }
        paintDial(c);
        c.popClip();
        kitpaint::drawBox(c, stage_, draw::kNone, kBorder);
    }

    // The direction that the stage shows, in its corner while it is another one than up: a drag turns it.
    void paintDial(draw::Canvas& c) {
        if (!facing_ && !dialing_) return;
        const int d = scale(56), x = stage_.right - d - scale(12), y = stage_.top + scale(12);
        const draw::Rect r{x, y, x + d, y + d};
        c.smoothEllipse({float(x), float(y)}, float(d), float(d), kPanel);
        c.smoothArc({float(x) + 1, float(y) + 1}, float(d - 2), float(d - 2), 0, 360, surface_.hot(r) || dialing_ ? kAccent : kBorderStrong, float(std::max(1, scale(1))));
        for (int i = 0; i < 8; ++i) {
            const double a = i * 3.14159265358979323846 / 4, reach = d * 0.42;
            const float w = float(scale(3));
            c.smoothEllipse({float(x + d / 2.0 + std::sin(a) * reach) - w / 2, float(y + d / 2.0 - std::cos(a) * reach) - w / 2}, w, w, facing_ == i * 4 ? kAccent : kDim);
        }
        effectpage::drawDirection(c, {x + d / 8, y + d / 8, x + d - d / 8, y + d - d / 8}, facing_, kAccent, float(scale(2)));
        const auto turn = [this, r](draw::Point p) {
            const int dx = p.x - (r.left + r.right) / 2, dy = p.y - (r.top + r.bottom) / 2;
            if (dx || dy) turnTo(int(std::lround(std::atan2(double(dx), double(-dy)) * 16 / 3.14159265358979323846)));
        };
        surface_.add({r, [this, turn](draw::Point p) { dialing_ = true, turn(p); }, [this, turn] { if (!keyPressRuns()) turn(press_); }, tr(L"Preview direction"), draw::Cursor::Hand,
                      [this] { dialing_ = false, invalidate(); }});
    }

    // The frames of the layer's image: a click shows one, a drag over several plays them.
    void setFrames(int a, int b) {
        changeLayer([&](stardraft::EffectLayer& l) {
            l.first = std::min(a, b), l.last = std::max(a, b);
            keepFrames(l);
        });
    }
    void paintStrip(draw::Canvas& c, const stardraft::EffectLayer& l) {
        const int n = effectpage::framesOf(l.image), most = usable(l), side = stripRect_.height(), step = side + scale(3), left = stage_.left;
        const bool all = l.first == 0 && l.last == most - 1;
        if (most > 1) {
            const int by = (stripRect_.top + stripRect_.bottom - scale(24)) / 2;
            const draw::Rect b{left, by, stripRect_.left - scale(6), by + scale(24)};
            kitui::button(c, surface_, b, tr(all ? L"One" : L"All"), kitui::Tone::Normal, [this, all, most] { setFrames(0, all ? 0 : most - 1); },
                          tr(all ? L"Show only the first frame" : L"Play all frames"));
        }
        stripMost_ = std::max(0, n * step - scale(3) - stripRect_.width());
        strip_ = std::clamp(strip_, 0, stripMost_);
        c.pushClip(stripRect_);
        const auto cell = [this, step, n](draw::Point p) { return std::clamp((p.x - stripRect_.left + strip_) / step, 0, std::max(0, n - 1)); };
        surface_.add({stripRect_,
                      [this, cell](draw::Point p) {
                          const int a = cell(press_), b = cell(p);
                          if (a == b && !moved_) return;
                          dragLayer(p, [&](stardraft::EffectLayer& at, int, int) { at.first = std::min(a, b), at.last = std::max(a, b), keepFrames(at); });
                      },
                      [this, cell] {
                          const int f = cell(press_);
                          const TriggerNode* e = effect();
                          const bool more = host() && (host()->modifiers() & draw::kShift) && e && size_t(layer_) < e->variable.layers.size();
                          setFrames(more ? e->variable.layers[size_t(layer_)].first : f, f);
                      },
                      tr(L"Frames that the image plays"), draw::Cursor::Hand, [this] { drop(); }});
        const int shown = stardraft::effectFrameAt(l, stardraft::effectCopyTime(l, l, time_, since()));
        for (int f = strip_ / step; f < n && f * step - strip_ < stripRect_.width(); ++f) {
            const int x = stripRect_.left + f * step - strip_;
            const draw::Rect r{x, stripRect_.top, x + side, stripRect_.bottom};
            const bool on = f >= l.first && f <= l.last;
            c.bitmap(effectpage::gThumbs.get(l.image, f, l.look, owner_, side, true), {0, 0, side, side}, r, false, f < most ? 255 : 70);
            c.text({r.left, r.bottom - scale(18), r.right - scale(4), r.bottom}, std::to_wstring(f), on ? draw::rgb(255, 255, 255) : draw::rgb(170, 170, 176), draw::kMiddle | draw::kRight);
            c.roundBox(r, draw::kNone, on ? kAccent : kBorder, 0.0f, on ? std::max(1, scale(2)) : 1);
            if (f == shown && l.last > l.first) c.fill({r.left + scale(2), r.bottom - scale(4), r.right - scale(2), r.bottom - scale(1)}, kAccentBright);
        }
        c.popClip();
        if (stripMost_ > 0) {
            const int w = stripRect_.width(), tw = std::max(scale(24), w * w / (w + stripMost_)), x = stripRect_.left + (w - tw) * strip_ / stripMost_;
            c.fill({x, stripRect_.bottom + scale(2), x + tw, stripRect_.bottom + scale(5)}, kBorderStrong);
        }
    }

    void paintTimeline(draw::Canvas& c, const TriggerVariable& v) {
        const auto& layers = v.layers;
        c.fill({0, time0_.top - scale(1), side_.left - scale(12), time0_.top}, kBorder);
        const int length = std::max(1, end()), y = time0_.top + scale(4), h = scale(26);
        const draw::Rect pb{time0_.left, y, time0_.left + h, y + h};
        kitui::iconButton(c, surface_, pb, playing_ ? UiIcon::Pause : UiIcon::Play, [this] { play(!playing_); }, tr(kitpaint::playTip(playing_, true)), kitui::Icon::Bare);
        const std::wstring now = effectpage::seconds(std::min(time_, length)) + tr(L" of ") + effectpage::seconds(length) + tr(L" s");
        const int nameW = std::clamp(time0_.width() / 4, scale(90), scale(170));
        const int rx = time0_.left + h + scale(8) + c.measure(tr(L"Repeat")) + scale(34);
        kitui::check(c, surface_, {time0_.left + h + scale(8), y, rx, y + h}, tr(L"Repeat"), v.effectRepeat, [this] { change([](TriggerVariable& e) { e.effectRepeat = !e.effectRepeat; }); },
                     tr(L"Repeat the effect until a trigger hides it"));
        // The ruler and the bars share a scale: the effect's length and some room after it.
        const int span = span_ ? span_ : std::max(24, length + length / 8), x0 = std::max(time0_.left + nameW, rx + scale(8)), x1 = time0_.right - scale(8);
        const float px = float(std::max(1, x1 - x0)) / span;
        timeLeft_ = x0, timeScale_ = px;
        const auto xOf = [&](int t) { return x0 + int(std::lround(t * px)); };
        const int rowsTop = time0_.top + scale(34), rh = barH();
        const double unit = px * 1000 / 42 > scale(450) ? 0.1 : px * 1000 / 42 > scale(90) ? 0.5 : px * 1000 / 42 > scale(30) ? 1 : 5;
        for (int i = 0; i * unit < span * effectpage::kFrameSeconds; ++i) {
            const int x = x0 + int(std::lround(i * unit / effectpage::kFrameSeconds * px));
            c.line(x, rowsTop - scale(6), x, rowsTop - scale(1), kBorderStrong);
            const std::wstring at = std::to_wstring(int(i * unit + 0.001)) + (unit < 1 ? L"." + std::to_wstring(int(std::lround(i * unit * 10)) % 10) : L"");
            if (x + scale(40) < x1) c.text({x - scale(20), time0_.top + scale(4), x + scale(20), rowsTop - scale(8)}, at, kFaint, draw::kMiddle | draw::kCenter);
        }
        surface_.add({{x0 - scale(6), time0_.top + scale(4), x1 + scale(8), rowsTop}, [this, x0, px, length](draw::Point p) {
                          playing_ = false, time_ = std::clamp(int(std::lround((p.x - x0) / px)), 0, length - 1), invalidate();
                      },
                      nullptr, now, draw::Cursor::Hand, nullptr});
        for (int d = 0; d < int(layers.size()); ++d) {  // the top layer first, as in the list
            const int k = int(layers.size()) - 1 - d, top = rowsTop + d * rh;
            const stardraft::EffectLayer& l = layers[size_t(k)];
            const draw::Rect row{time0_.left, top, time0_.right, top + rh};
            rows_.push_back({row, k});
            const bool sel = k == layer_;
            surface_.add({row, nullptr, [this, k] { select(k); }, L"", draw::Cursor::Arrow, nullptr, tr(L"Layer")});
            const int pic = std::min(rh - scale(2), scale(22)), py = top + (rh - pic) / 2;
            c.bitmap(effectpage::gThumbs.get(l.image, (l.first + l.last) / 2, l.look, owner_, pic, false), {0, 0, pic, pic}, {row.left, py, row.left + pic, py + pic}, false, l.visible ? 255 : 90);
            c.text({row.left + pic + scale(8), top, x0 - scale(10), top + rh}, datEntryName("images", l.image), sel ? kAccent : l.visible ? kText : kFaint, draw::kMiddle | draw::kEllipsis);
            // An area that goes on over the end of the effect: its first start, and the bar ends with the effect.
            const int cycle = stardraft::effectCycle(l, v.effectRepeat), from = cycle ? l.start % cycle : l.start, stop = cycle ? std::min(from + l.length, length) : from + l.length;
            const draw::Rect b{xOf(from), top + scale(2), std::max(xOf(from) + scale(4), xOf(stop)), top + rh - scale(2)};
            if (const int more = stardraft::effectCopies(l).back().start - l.start; more > 0)  // until the last copy ends
                c.roundBox({b.left, b.top + (b.bottom - b.top) / 3, std::max(b.right, xOf(cycle ? std::min(from + l.length + more, length) : from + l.length + more)), b.bottom - (b.bottom - b.top) / 3}, sel ? kAccent : kBorderStrong, draw::kNone, float(scale(2)));
            c.roundBox(b, sel ? kAccent : surface_.hot(b) ? kBorderHot : kBorderStrong, draw::kNone, float(scale(3)));
            if (l.last > l.first && l.step * px >= scale(5))  // its frames
                for (int t = l.step; from + t < stop; t += l.step) c.fill({xOf(from + t), b.top, xOf(from + t) + 1, b.bottom}, kBg, 150);
            const auto bar = [&](draw::Rect r, int part) {
                surface_.add({r,
                              [this, k, part, px, span, cycle](draw::Point p) {
                                  if (layer_ != k) select(k);
                                  span_ = span;
                                  dragLayer(p, [&](stardraft::EffectLayer& at, int dx, int) {
                                      if (cycle) at.start %= cycle;
                                      const int by = int(std::lround(dx / px)), stop = at.start + at.length;
                                      if (part == 0) at.start = std::clamp(at.start + by, 0, std::max(0, std::min(cycle ? cycle - 1 : stardraft::kEffectMaxFrames, stardraft::kEffectMaxFrames - at.length)));
                                      else if (part < 0) at.start = std::clamp(at.start + by, 0, stop - 1), at.length = stop - at.start;
                                      else at.length = std::clamp(at.length + by, 1, stardraft::kEffectMaxFrames - at.start);
                                  });
                              },
                              [this, k] { select(k); }, L"", part ? draw::Cursor::SizeWE : draw::Cursor::SizeAll, [this] { drop(); }, tr(L"Timeline")});
            };
            if (const int turns = sel && l.pattern != stardraft::EffectPattern::None ? effectpage::patternTurns(l) : 0) {  // the delay: where each copy ends, the last one a handle
                const int d = scale(2), half = scale(6), mid = (b.top + b.bottom) / 2;
                for (int i = 1; i < turns && l.delay * px >= scale(5); ++i) {
                    const int x = xOf(from + l.length + i * l.delay);
                    if (cycle && x > xOf(length)) break;  // (an area that goes on over the end)
                    c.ellipse({x - d, mid - d, x + d + 1, mid + d + 1}, kTrigAmber, draw::kNone);
                }
                const int x = xOf(cycle ? length : l.start + l.length + turns * l.delay) + scale(12);
                const draw::Rect knob{x - half, mid - half, x + half + 1, mid + half + 1};
                const bool room = knob.right <= time0_.right + scale(8);  // (the span does not count a hidden layer)
                if (room) c.ellipse(knob, kTrigAmber, surface_.hot(knob) ? draw::rgb(255, 255, 255) : draw::rgb(0, 0, 0));
                if (room) surface_.add({knob, [this, px, span, turns](draw::Point p) {
                                  span_ = span;
                                  dragLayer(p, [&](stardraft::EffectLayer& at, int dx, int) { at.delay += int(std::lround(dx / px / turns)), stardraft::fixEffectPattern(at); });
                              },
                              nullptr, tr(L"Delay between copies, in game frames"), draw::Cursor::SizeWE, [this] { drop(); }, tr(L"Timeline")});
            }
            const int edge = std::min(scale(7), std::max(1, b.width() / 3));
            bar(b, 0), bar({b.left - scale(3), b.top, b.left + edge, b.bottom}, -1), bar({b.right - edge, b.top, b.right + scale(3), b.bottom}, 1);
        }
        marks_.clear();
        if (!v.effectSounds.empty()) {  // the sounds, in a row of their own
            const int top = rowsTop + int(layers.size()) * rh, size = std::min(rh, scale(20));
            c.icon({time0_.left + scale(2), top + (rh - scale(18)) / 2, time0_.left + scale(20), top + (rh + scale(18)) / 2}, int(UiIcon::Sound), kDim, scale(16));
            c.text({time0_.left + std::min(rh - scale(2), scale(22)) + scale(8), top, x0 - scale(10), top + rh}, tr(L"Sounds"), kText, draw::kMiddle | draw::kEllipsis);
            for (int i = 0; i < int(v.effectSounds.size()); ++i) {
                const auto& s = v.effectSounds[size_t(i)];
                const int x = xOf(s.start), y = top + (rh - size) / 2;
                const draw::Rect r{x - size / 2, y, x - size / 2 + size, y + size};
                marks_.push_back({r, i});
                c.icon(r, int(UiIcon::Sound), surface_.hot(r) ? kAccentBright : kAccent, size);
                surface_.add({r, [this, i, px, span](draw::Point p) {
                                  span_ = span;
                                  drag(p, [&](TriggerVariable& at, int dx, int) {
                                      if (size_t(i) < at.effectSounds.size())
                                          at.effectSounds[size_t(i)].start = std::clamp(at.effectSounds[size_t(i)].start + int(std::lround(dx / px)), 0, stardraft::kEffectMaxFrames - 1);
                                  });
                              },
                              [this, i] { hear(i); }, widen(s.sound), draw::Cursor::SizeWE, [this] { drop(); }, tr(L"Sound")});
            }
        }
        if (time_ < length) {
            const int x = xOf(time_);
            c.fill({x, rowsTop - scale(8), x + std::max(1, scale(1)), rowsTop + rh * (int(layers.size()) + !v.effectSounds.empty())}, kTrigAmber);
            const draw::Point tri[3] = {{x - scale(5), rowsTop - scale(14)}, {x + scale(6), rowsTop - scale(14)}, {x, rowsTop - scale(7)}};
            c.polygon(tri, 3, kTrigAmber);
        }
    }

    static draw::Rect clipTop(draw::Rect r, int top) { return r.bottom <= top ? draw::Rect{} : draw::Rect{r.left, std::max(r.top, top), r.right, r.bottom}; }
    void paintSide(draw::Canvas& c, const std::vector<stardraft::EffectLayer>& layers) {
        const int n = int(layers.size()), rh = sideRowH(), l = side_.left, r = side_.right;
        const draw::Rect all{l, scale(kTop - 6), width(), height()};
        c.pushClip(all);
        const size_t hits = surface_.hits.size(), rows = rows_.size();
        paintSideParts(c, layers, n, rh, l, r);
        for (size_t i = hits; i < surface_.hits.size(); ++i) surface_.hits[i].r = clipTop(surface_.hits[i].r, all.top);  // (nothing under the title takes a click)
        for (size_t i = rows; i < rows_.size(); ++i) rows_[i].first = clipTop(rows_[i].first, all.top);
        c.popClip();
        if (downMost_ <= 0) return;
        const int h = all.height(), th = std::max(scale(24), h * h / (h + downMost_)), y = all.top + (h - th) * down_ / downMost_;
        c.fill({r + scale(6), y, r + scale(9), y + th}, kBorderStrong);
    }
    void paintSideParts(draw::Canvas& c, const std::vector<stardraft::EffectLayer>& layers, int n, int rh, int l, int r) {
        int y = kitpaint::drawSectionHeader(c, l, r, side_.top, scale(kHead - 6), tr(L"Layers"));
        const bool room = n < stardraft::kEffectLayers;
        if (n) {
            const draw::Rect plus{r - scale(24), side_.top - scale(3), r, side_.top + scale(21)};
            kitui::iconButton(c, surface_, plus, UiIcon::Add, [this, plus] { addImage(plus); }, tr(room ? L"Add image" : L"An effect has at most 8 layers"), kitui::Icon::Bare, false, room);
        }
        for (int d = 0; d < n; ++d) {
            const int k = n - 1 - d;
            const stardraft::EffectLayer& x = layers[size_t(k)];
            const draw::Rect row{l, y, r, y + rh};
            rows_.push_back({row, k});
            const bool sel = k == layer_, over = surface_.hot(row);
            kitpaint::drawListRow(c, row, sel, over);
            std::wstring about = tr(widen(stardraft::effectLook(x.look).label));
            if (x.last > x.first) about += tr(L", frames ") + std::to_wstring(x.first) + tr(L" to ") + std::to_wstring(x.last);
            if (x.copies > 1) about += L", " + std::to_wstring(x.copies) + tr(L" copies");
            surface_.add({row, nullptr, [this, k] { select(k); }, L"", draw::Cursor::Arrow, nullptr, tr(L"Layer")});
            kitui::reorderRow(c, surface_, "layers", row, d, [this, n](int from, int to) {
                change([&](TriggerVariable& v) {
                    if (int(v.layers.size()) != n) return;
                    const int a = n - 1 - from, b = n - 1 - to;
                    const stardraft::EffectLayer moved = v.layers[size_t(a)];
                    v.layers.erase(v.layers.begin() + a), v.layers.insert(v.layers.begin() + b, moved), layer_ = b;
                });
            }, n > 1);
            const int side = rh - scale(4);
            const draw::Rect pic{l + scale(18), y + scale(2), l + scale(18) + side, y + scale(2) + side};
            const int frame = std::max(x.first, stardraft::effectFrameAt(x, stardraft::effectCopyTime(x, x, time_, since())));
            c.bitmap(effectpage::gThumbs.get(x.image, x.last > x.first ? (x.first + x.last) / 2 : frame, x.look, owner_, side, false), {0, 0, side, side}, pic);
            surface_.add({pic, nullptr, [this, k, pic] { select(k), changeImage({pic.left, pic.bottom}); }, tr(L"Change image"), draw::Cursor::Hand});
            const bool many = x.pattern != stardraft::EffectPattern::None;
            const int tx = pic.right + scale(8), tr0 = r - scale(over || many ? 58 : 32);
            const draw::Color ink = x.visible ? kitpaint::rowText(sel) : kFaint;
            c.text({tx, y, tr0, y + rh}, datEntryName("images", x.image), ink, draw::kMiddle | draw::kEllipsis);
            surface_.add({{tx, y, tr0, y + rh}, nullptr, nullptr, about, draw::Cursor::Arrow});  // (on the name only: the row's icons have tooltips of their own)
            const draw::Rect eye{r - scale(28), y + (rh - scale(24)) / 2, r - scale(4), y + (rh + scale(24)) / 2};
            if (many && !over) effectpage::drawPattern(c, {eye.left - scale(24), eye.top + scale(2), eye.left - scale(4), eye.bottom - scale(2)}, x.pattern, kDim, kDim, -1);
            kitpaint::drawEye(c, eye, x.visible, surface_.hot(eye));
            surface_.add({eye, nullptr, [this, k] { change([&](TriggerVariable& v) { if (size_t(k) < v.layers.size()) v.layers[size_t(k)].visible = !v.layers[size_t(k)].visible; }); }, tr(x.visible ? L"Hide layer" : L"Show layer")});
            if (over) kitui::iconButton(c, surface_, {eye.left - scale(26), eye.top, eye.left - scale(2), eye.bottom}, UiIcon::Delete, [this, k] { removeLayer(k); }, tr(L"Delete layer"));
            y += rh;
        }
        kitui::reorderDropLine(c, surface_, "layers");
        if (!n) {  // (a new effect: the button with its name)
            const draw::Rect plus{l, y, r, y + scale(30)};
            kitui::addRow(c, surface_, plus, tr(L"Add image"), [this, plus] { addImage(plus); });
            return;
        }
        const stardraft::EffectLayer& at = layers[size_t(layer_)];
        // The colors in one row: the five looks as they are on the layer's own image, then the flat colors.
        y = kitpaint::drawSectionHeader(c, l, r, colorsTop(n), scale(kHead - 6), tr(L"Color"));
        const auto& looks = stardraft::effectLooks();
        const int gap = scale(4), count = int(looks.size()), w = (r - l - gap * (count - 1)) / count, frame = (at.first + at.last) / 2;
        for (size_t i = 0; i < looks.size(); ++i) {
            const auto& look = looks[i];
            const bool flat = look.color >= 0, on = at.look == look.look;
            const draw::Rect s{l + int(i) * (w + gap), y, l + int(i) * (w + gap) + w, y + scale(kColors)};
            if (flat) {
                c.fill(s, draw::rgb(look.rgb >> 16 & 255, look.rgb >> 8 & 255, look.rgb & 255));
            } else {
                c.fill(s, draw::rgb(72, 72, 80));
                const int side = std::min(s.width(), s.height()), top = (s.top + s.bottom - side) / 2;
                c.bitmap(effectpage::gThumbs.get(at.image, frame, look.look, owner_, side, false), {0, 0, side, side}, {(s.left + s.right - side) / 2, top, (s.left + s.right + side) / 2, top + side});
            }
            c.roundBox(s, draw::kNone, on ? kAccent : surface_.hot(s) ? kBorderHot : kBorder, 0.0f, on ? std::max(2, scale(2)) : 1);
            tries_.push_back({clipTop(s, scale(kTop - 6)), -1, int(look.look)});
            surface_.add({s, nullptr, [this, pick = look.look] { changeLayer([&](stardraft::EffectLayer& x) { x.look = pick, keepFrames(x); }); }, tr(widen(look.label))});
        }
        if (at.pattern != stardraft::EffectPattern::None) paintPattern(c, at, n, l, r);
        kitpaint::drawSectionHeader(c, l, r, fieldsTop(n) - scale(kHead), scale(kHead - 6), tr(L"Position"));
        const wchar_t* names[kFields] = {L"X", L"Y", L"Move X", L"Move Y", L"Frame time", L"Copies", L"Delay"};
        const wchar_t* tips[kFields] = {L"Pixels to the right of the effect's place", L"Pixels below the effect's place", L"Pixels that the image moves to the right",
                                        L"Pixels that the image moves down", L"Game frames that each animation frame shows", L"Number of copies in the pattern", L"Delay between copies, in game frames"};
        for (int i = 0; i < kFields; ++i) {
            if (!fields_[i].visible()) continue;
            const draw::Rect f = fields_[i].frame(), label{f.right == r ? l + (r - l) / 2 : l, f.top, f.left - scale(6), f.bottom};
            kitpaint::drawFieldLabel(c, label, tr(names[i]), false);
            surface_.add({label, nullptr, nullptr, tr(tips[i]), draw::Cursor::Arrow});
        }
    }

    // The patterns, playing: a click takes one, the mouse on one shows it on the stage. Under them the copies.
    void paintPattern(draw::Canvas& c, const stardraft::EffectLayer& at, int n, int l, int r) {
        const int y = kitpaint::drawSectionHeader(c, l, r, patternTop(n), scale(kHead - 6), tr(L"Pattern"));
        const auto& all = stardraft::effectPatterns();
        const int count = int(all.size()), gap = scale(4), w = (r - l - gap * (count - 1)) / count;
        for (int i = 0; i < count; ++i) {
            const draw::Rect s{l + i * (w + gap), y, l + i * (w + gap) + w, y + scale(kTiles)};
            const bool on = at.pattern == all[size_t(i)].pattern, hot = surface_.hot(s);
            c.fill(s, kPanel);
            effectpage::drawPattern(c, {s.left + scale(3), s.top + scale(3), s.right - scale(3), s.bottom - scale(3)}, all[size_t(i)].pattern, on ? kAccent : hot ? kText : kDim, kBorderStrong,
                                    playing_ ? time_ : -1);
            c.roundBox(s, draw::kNone, on ? kAccent : hot ? kBorderHot : kBorder, 0.0f, on ? std::max(2, scale(2)) : 1);
            tries_.push_back({clipTop(s, scale(kTop - 6)), i, -1});
            surface_.add({s, nullptr, [this, p = all[size_t(i)].pattern] { setPattern(p); }, tr(widen(all[size_t(i)].label))});
        }
        // The copies as dots: a click or a drag sets how many.
        const draw::Rect dots{l, y + scale(kTiles + 4), r, y + scale(kTiles + 20)};
        const float step = float(r - l) / stardraft::kEffectCopies, d = std::min(step * 0.62f, float(scale(8))), mid = (dots.top + dots.bottom) / 2.0f;
        for (int i = 0; i < stardraft::kEffectCopies; ++i)
            c.smoothEllipse({l + step * (float(i) + 0.5f) - d / 2, mid - d / 2}, d, d, i < at.copies ? kTrigAmber : surface_.hot(dots) ? kBorderHot : kBorderStrong);
        const auto take = [l, step](stardraft::EffectLayer& x, draw::Point p) { x.copies = std::max(1, int(float(p.x - l) / step) + 1), stardraft::fixEffectPattern(x); };
        const auto set = [this, take] { changeLayer([&](stardraft::EffectLayer& x) { take(x, press_); }); };  // (also a click that moved a pixel)
        surface_.add({dots, [this, take](draw::Point p) { dragLayer(p, [&](stardraft::EffectLayer& x, int, int) { take(x, p); }); },
                      [this, set] { if (!keyPressRuns()) set(); }, tr(L"Number of copies in the pattern"), draw::Cursor::Hand, [this, set] { before_ ? drop() : set(); }});
    }

    void menuAt(draw::Point p) {
        int k = -1;
        for (const auto& [r, i] : rows_)
            if (r.contains(p)) k = i;
        if (stage_.contains(p)) k = layerAt(p);
        const TriggerNode* n = effect();
        if (!n || n->variable.layers.empty() || !showMenu) return;
        std::vector<stardraft::kit::MenuItem> items;
        const auto item = [&](const wchar_t* label, UiIcon icon, std::function<void()> run, bool on = true, const wchar_t* key = L"") {
            stardraft::kit::MenuItem it;
            it.label = tr(label), it.icon = int(icon), it.run = std::move(run), it.enabled = on, it.shortcut = key;
            items.push_back(std::move(it));
        };
        for (const auto& [r, i] : marks_)
            if (r.contains(p)) {
                item(L"Change sound\x2026", UiIcon::Sound, [this, i, p] { later([this, i, p] { changeSound(i, p); }); });
                item(L"Play sound", UiIcon::Play, [this, i] { hear(i); });
                items.emplace_back().separator = true;
                item(L"Delete sound", UiIcon::Delete, [this, i] {
                    change([&](TriggerVariable& v) { if (size_t(i) < v.effectSounds.size()) v.effectSounds.erase(v.effectSounds.begin() + i); });
                });
                return showMenu(p, std::move(items));
            }
        // For the whole effect: also where there is no layer.
        const int when = time0_.contains(p) && p.x >= timeLeft_ ? int(std::lround((p.x - timeLeft_) / timeScale_)) : time_;
        const auto whole = [&] {
            item(L"Add sound\x2026", UiIcon::Sound, [this, p, when] { later([this, p, when] { addSound(p, when); }); }, n->variable.effectSounds.size() < size_t(stardraft::kEffectSounds), L"S");
            static const wchar_t* const names[8] = {L"Up", L"Up right", L"Right", L"Down right", L"Down", L"Down left", L"Left", L"Up left"};
            std::vector<stardraft::kit::MenuItem> sub;
            for (int i = 0; i < 8; ++i) {
                stardraft::kit::MenuItem it;
                it.picture = [i](draw::Canvas& c, draw::Rect r, draw::Color ink) { effectpage::drawDirection(c, r, i * 4, ink, float(scale(2))); };
                it.label = tr(names[i]), it.radio = true, it.checked = facing_ == i * 4, it.run = [this, i] { turnTo(i * 4); };
                it.shortcut = i * 4 == ((facing_ + 4) & 31) ? L"." : i * 4 == ((facing_ - 4) & 31) ? L"," : L"";
                sub.push_back(std::move(it));
            }
            item(L"Preview direction", UiIcon::Fit, nullptr);
            items.back().sub = std::move(sub);
        };
        if (k < 0 || size_t(k) >= n->variable.layers.size()) {
            if (stage_.contains(p) || time0_.contains(p)) whole(), showMenu(p, std::move(items));
            return;
        }
        select(k);
        item(L"Change image\x2026", UiIcon::DatImages, [this, p] { later([this, p] { changeImage(p); }); });
        item(L"Duplicate layer", UiIcon::Duplicate, [this, k] {
            change([&](TriggerVariable& v) {
                if (v.layers.size() >= size_t(stardraft::kEffectLayers) || size_t(k) >= v.layers.size()) return;
                const stardraft::EffectLayer copy = v.layers[size_t(k)];
                v.layers.insert(v.layers.begin() + k + 1, copy), layer_ = k + 1;
            });
        }, n->variable.layers.size() < size_t(stardraft::kEffectLayers));
        const stardraft::EffectLayer& at = n->variable.layers[size_t(k)];
        std::vector<stardraft::kit::MenuItem> sub;
        for (const auto& info : stardraft::effectPatterns()) {
            stardraft::kit::MenuItem it;
            it.label = tr(widen(info.label)), it.shortcut = std::to_wstring(int(info.pattern)), it.radio = true, it.checked = at.pattern == info.pattern;
            it.run = [this, p = info.pattern] { setPattern(p); };
            it.picture = [p = info.pattern](draw::Canvas& c, draw::Rect r, draw::Color ink) { effectpage::drawPattern(c, r, p, ink, ink, -1); };
            sub.push_back(std::move(it));
        }
        sub.emplace_back().separator = true;
        for (const int d : {1, -1}) {
            stardraft::kit::MenuItem it;
            it.label = tr(d > 0 ? L"Add copy" : L"Remove copy"), it.shortcut = d > 0 ? L"+" : L"-";
            it.enabled = at.pattern != stardraft::EffectPattern::None && (d > 0 ? at.copies < stardraft::kEffectCopies : at.copies > (at.pattern == stardraft::EffectPattern::Cross ? 4 : 2));
            it.run = [this, d] { addCopies(d); };
            sub.push_back(std::move(it));
        }
        item(L"Pattern", UiIcon::Grid, nullptr);
        items.back().sub = std::move(sub);
        items.emplace_back().separator = true;
        whole();
        items.emplace_back().separator = true;
        item(L"Delete layer", UiIcon::Delete, [this, k] { removeLayer(k); }, true, L"Del");
        showMenu(p, std::move(items));
    }
};
