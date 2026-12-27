#pragma once
// What the editor's UI draws on: the control kit and the panes paint through this, never through a system API, so
// the same UI code runs on every system (the SDL program's canvas: apps/kit_sdl/canvas_imgui.h).
//
// Coordinates are pixels of the surface (already scaled for the display), right and bottom edges exclusive.
// Colors are 0x00BBGGRR (as the kit's color tokens); kNone: nothing is drawn.

#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

namespace stardraft::draw {

using Color = uint32_t;
constexpr Color kNone = 0xFFFFFFFF;
constexpr Color rgb(int r, int g, int b) { return Color(r & 255) | Color(g & 255) << 8 | Color(b & 255) << 16; }

struct Point {
    int x = 0, y = 0;
};
struct Rect {
    int left = 0, top = 0, right = 0, bottom = 0;
    Rect() = default;
    Rect(int l, int t, int r, int b) : left(l), top(t), right(r), bottom(b) {}
    // From any rectangle type with the same four fields (the Win32 RECT, while the panes still use it).
    template <class R, class = decltype(R{}.left + R{}.top + R{}.right + R{}.bottom)>
    Rect(const R& r) : left(int(r.left)), top(int(r.top)), right(int(r.right)), bottom(int(r.bottom)) {}
    int width() const { return right - left; }
    int height() const { return bottom - top; }
    bool empty() const { return right <= left || bottom <= top; }
    bool contains(Point p) const { return p.x >= left && p.x < right && p.y >= top && p.y < bottom; }
    bool operator==(const Rect&) const = default;
};

// A font of the surface (the canvas makes and keeps them). Empty: none.
struct Font {
    const void* handle = nullptr;
    explicit operator bool() const { return handle != nullptr; }
};
struct FontMetrics {
    int height = 0, descent = 0;
};

// An image the canvas can draw (a unit's icon, a portrait). Its pixels are the canvas's own (a GDI bitmap, a texture).
struct Image {
    const void* handle = nullptr;
    int w = 0, h = 0;
    explicit operator bool() const { return handle != nullptr; }
};

// Pixels the program makes (the minimap, a palette's pictures): RGBA, premultiplied alpha, rows from the top. Each
// canvas makes its own copy (a GDI bitmap, a texture) when it first draws it, and again after `changed()`.
class Bitmap {
public:
    Bitmap() = default;
    Bitmap(int w, int h) { resize(w, h); }
    void resize(int w, int h) {
        w_ = w, h_ = h;
        px_.assign(size_t(w > 0 ? w : 0) * size_t(h > 0 ? h : 0), 0);
        changed();
    }
    int width() const { return w_; }
    int height() const { return h_; }
    uint32_t* pixels() { return px_.data(); }  // 0xAABBGGRR (bytes R, G, B, A)
    const uint32_t* pixels() const { return px_.data(); }
    // After a change of the pixels.
    void changed() { ++revision_; }
    // Every pixel is opaque (alpha 255): a canvas may copy it without blending (and keep a scaled copy).
    bool opaque = false;
    uint64_t revision() const { return revision_; }
    // (For canvases: their copy of the pixels and the revision it is of.)
    struct Native {
        virtual ~Native() = default;
        uint64_t revision = 0;
    };
    std::unique_ptr<Native> native;

private:
    int w_ = 0, h_ = 0;
    std::vector<uint32_t> px_;
    uint64_t revision_ = 1;
};

// How text sits in its box. '&' is not special.
enum TextFlags : unsigned {
    kLeft = 0,
    kCenter = 1,
    kRight = 2,
    kMiddle = 4,          // in the middle of the box from top to bottom (else at the top; one line only)
    kEllipsis = 8,        // "..." at the end when it does not fit
    kWrap = 16,           // lines broken between words to fit the width (else one line)
    kPathEllipsis = 32,   // "..." in the middle of a file path when it does not fit
    kBottom = 64,         // at the bottom of the box (one line only)
    kPrefix = 128,        // "&" marks an access key: the letter after it is underlined, and the "&" is not drawn
    kPrefixHidden = 256,  // the "&" is not drawn and no letter is underlined (else "&" is text)
    kAsIs = 512,          // the user's or the game's text: never the program's translation of it (measureBox too)
};

enum class LineStyle { Solid, Dash, Dot };

// A font by what it is for; the canvas makes it and keeps it.
enum class Face { Ui, Mono, Glyphs /*the icon glyph font (Segoe MDL2 Assets on Windows)*/, Game /*the game's own, once the program has it; until then Ui*/ };
// The smallest text of the program, at 100 % (a FontDesc's px: 15 is the UI's own size). A font that asks for less gets this.
constexpr int kMinTextPx = 14;

struct FontDesc {
    Face face = Face::Ui;
    int px = 0;  // the height of the letters in pixels; 0: the UI's size
    bool bold = false, italic = false, underline = false;
    bool zoomed = false;  // text that the user zooms, or the game's own: it can be smaller than the smallest text (kMinTextPx)
    int weight = 0;  // 0: bold (700) or the UI font's own weight; else this one (the About box's title: 600)
};

class Canvas {
public:
    virtual ~Canvas() = default;

    // `r` filled with `c`; `alpha` 255: opaque.
    virtual void fill(Rect r, Color c, uint8_t alpha = 255) = 0;
    // A box with rounded corners of `radius` px: filled with `fill`, with a `line` of `width` px inside `r`.
    virtual void roundBox(Rect r, Color fill, Color line, float radius, int width = 1) = 0;
    // The same outline, smoothed (antialiased).
    virtual void smoothRoundOutline(Rect r, float radius, Color line, float width = 1.0f) = 0;
    // Smooth (antialiased) shapes at pixel positions that need not be whole (a pixel's middle is at +0.5); `alpha` 255:
    // opaque. The default draws them unsmoothed (a canvas that can smooth overrides them).
    struct PointF {
        float x = 0, y = 0;
    };
    virtual void smoothLine(PointF a, PointF b, Color c, float width = 1.0f, uint8_t alpha = 255) {
        line(int(a.x), int(a.y), int(b.x), int(b.y), c, int(width + 0.5f));
        (void)alpha;
    }
    virtual void smoothFrame(PointF topLeft, float w, float h, Color c, float width = 1.0f, uint8_t alpha = 255) {
        frame({int(topLeft.x), int(topLeft.y), int(topLeft.x + w) + 1, int(topLeft.y + h) + 1}, c, int(width + 0.5f));
        (void)alpha;
    }
    // An arc of the ellipse in the box (x, y, w, h), from `startDeg` (0: right, 90: down) for `sweepDeg` degrees.
    virtual void smoothArc(PointF topLeft, float w, float h, float startDeg, float sweepDeg, Color c, float width = 1.0f) {
        (void)startDeg, (void)sweepDeg;
        ring({int(topLeft.x), int(topLeft.y), int(topLeft.x + w) + 1, int(topLeft.y + h) + 1}, c, int(width + 0.5f));
    }
    virtual void smoothPolygon(const PointF* pts, int n, Color fill) {
        std::vector<Point> ps;
        for (int i = 0; i < n; ++i) ps.push_back({int(pts[i].x), int(pts[i].y)});
        polygon(ps.data(), n, fill);
    }
    virtual void smoothEllipse(PointF topLeft, float w, float h, Color fill) {
        ellipse({int(topLeft.x), int(topLeft.y), int(topLeft.x + w) + 1, int(topLeft.y + h) + 1}, fill, kNone);
    }
    // A line through the points with round joints and ends (closed: back to the first; one point: a dot).
    virtual void smoothStroke(const PointF* pts, int n, bool closed, Color c, float width) {
        const auto dot = [&](PointF p) { smoothEllipse({p.x - width / 2, p.y - width / 2}, width, width, c); };
        for (int i = 0; i + 1 < n; ++i) smoothLine(pts[i], pts[i + 1], c, width);
        if (closed && n > 2) smoothLine(pts[n - 1], pts[0], c, width);
        for (int i = 0; i < n; ++i)
            if (n == 1 || width > 2) dot(pts[i]);
    }
    // `n` four-cornered convex pieces (4 points each) of one shape, with no line between two that touch.
    virtual void fillQuads(const PointF* pts, int n, Color fill, uint8_t alpha = 255) {
        for (int i = 0; i < n; ++i) smoothPolygon(pts + i * 4, 4, fill);
        (void)alpha;
    }
    // An ellipse in `r` (as a GDI Ellipse: `r` includes the outline).
    virtual void ellipse(Rect r, Color fill, Color line) = 0;
    // An ellipse's outline in `r`, `width` px wide.
    virtual void ring(Rect r, Color line, int width = 1, LineStyle style = LineStyle::Solid) = 0;
    // A rectangle's outline inside `r`.
    virtual void frame(Rect r, Color line, int width = 1, LineStyle style = LineStyle::Solid) = 0;
    virtual void line(int x0, int y0, int x1, int y1, Color c, int width = 1, LineStyle style = LineStyle::Solid) = 0;
    // Lines from point to point.
    virtual void polyline(const Point* pts, int n, Color c, int width = 1, LineStyle style = LineStyle::Solid) = 0;
    // A filled polygon.
    virtual void polygon(const Point* pts, int n, Color fill, Color line = kNone) = 0;

    // Drawing only inside `r` (and inside the clip before it) until popClip().
    virtual void pushClip(Rect r) = 0;
    virtual void popClip() = 0;
    // A child view: drawing clipped to `r`, and (0, 0) at r's top left corner, until popView().
    virtual void pushView(Rect r) = 0;
    virtual void popView() = 0;

    // Text in the current font.
    virtual void text(Rect r, std::wstring_view t, Color c, unsigned flags = kMiddle) = 0;
    // One run of text from `at` (its top left corner), each character at its own advance (no pairs moved closer, as
    // text() may move them): text that is measured piece by piece with measure() and drawn the same way (the game's text).
    virtual void textAt(Point at, std::wstring_view t, Color c) {
        const int w = measure(t), h = metrics().height;
        text({at.x, at.y, at.x + w + h, at.y + h + h}, t, c, kLeft);
    }
    virtual int measure(std::wstring_view t) = 0;
    // The width of `t` as textAt() draws it (a canvas that puts each character at a rounded advance gives their sum).
    virtual int measureAt(std::wstring_view t) { return measure(t); }
    // The size of `t` drawn with `flags` in a box `width` wide (kWrap: its lines' height).
    virtual Point measureBox(std::wstring_view t, int width, unsigned flags) = 0;
    virtual FontMetrics metrics() = 0;
    // Makes `f` the current font; returns the one before.
    virtual Font setFont(Font f) = 0;
    virtual Font font(const FontDesc& d) = 0;

    // Part `src` of `b` into `dst` (scaled; `smooth`: filtered, else nearest pixels), with `alpha` (255: as it is).
    virtual void bitmap(Bitmap& b, Rect src, Rect dst, bool smooth = false, uint8_t alpha = 255) = 0;
    // The pictures drawn from now on: nearest pixels (on: pixel art enlarged stays sharp) or as the canvas draws them
    // (off, the default). A canvas that filters every picture has it; the others draw nearest pixels anyway.
    virtual void nearest(bool on) { (void)on; }
    // `b` mapped onto the quad `pts` (4 corners in order, convex): corner k shows the bitmap's point uv[k] (0 to 1 of its
    // width and height), with `alpha`. The default draws nothing (a canvas that can map a picture onto a shape has it).
    virtual void bitmapQuad(Bitmap& b, const PointF* pts, const PointF* uv, uint8_t alpha = 255) { (void)b, (void)pts, (void)uv, (void)alpha; }

    // A UI icon (apps/editor/res/ui_icons.h) in the middle of `r`, in color `c`, at the atlas size for `px` pixels.
    virtual void icon(Rect r, int icon, Color c, int px) = 0;
    // The program's icon resource `resourceId` at `px` pixels, its top left corner at r's (the GDI canvas only so far).
    virtual void resourceIcon(Rect r, int resourceId, int px) { (void)r, (void)resourceId, (void)px; }
    // A texture the host's GPU device made (an SDL_GPUTexture with sampler usage, on the SDL canvas), drawn filling
    // `dst`. The default draws nothing: the GDI canvas has no GPU textures.
    virtual void externalImage(const void* gpuTexture, Rect dst) { (void)gpuTexture, (void)dst; }
    // `img` in the middle of `box`, made smaller to fit.
    virtual void fitted(const Image& img, Rect box) = 0;
    // (Exploration) The UI skin's picture for `role` in `r` (kit_sdl/skin.h). False: there is none, the caller paints its own.
    virtual bool skin(const char* role, Rect r) { (void)role, (void)r; return false; }
    // (Exploration) From here on (false: no longer) the icons are a tool bar's: a skin gives them its symbol color.
    virtual void toolSymbols(bool on) { (void)on; }
    // The color of a tool bar's symbol that is painted in `c` (a skin's, or `c`).
    virtual Color symbol(Color c) const { return c; }
};
// (Exploration) The icons that a tool bar's paint draws are its symbols (Canvas::toolSymbols), to the end of the scope.
struct ToolSymbols {
    explicit ToolSymbols(Canvas& canvas) : c(canvas) { c.toolSymbols(true); }
    ~ToolSymbols() { c.toolSymbols(false); }
    ToolSymbols(const ToolSymbols&) = delete;
    ToolSymbols& operator=(const ToolSymbols&) = delete;
    Canvas& c;
};

}  // namespace stardraft::draw
