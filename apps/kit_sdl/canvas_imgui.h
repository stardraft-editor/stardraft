#pragma once
// The kit's Canvas (apps/common/canvas.h) on Dear ImGui's draw lists. The SDL host (sdl_host.h) paints each window into
// an ImDrawList of its own and draws it with ImGui's SDL_GPU backend. The canvas works in the window's pixels, so the
// fonts are sized in pixels too. Bitmaps and images are GPU textures; the canvas makes them and keeps them.
//
// Limits: bold has the UI font's bold face (the UI face's text only; code stays regular); italic uses the regular face; the glyph face (Face::Glyphs) is the UI face; a smooth or nearest
// bitmap is drawn with the linear filter.

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "canvas.h"
#include "imgui.h"
#include <SDL3/SDL_gpu.h>

namespace stardraft::kit_sdl {

// What a font is in the canvas: an ImGui font, a size in pixels and the underline. Made by ImguiCanvas::font().
struct FontEntry {
    ImFont* face = nullptr;
    int px = 15;
    bool underline = false;
};

// The UI fonts (fontDir first, then the system's; on Windows the system's first: Latin, then Korean and Chinese merged
// in) and the monospace font, into the current ImGui context. Call it before the first frame. Returns what was loaded, for the log.
std::string loadFonts(const std::string& fontDir);
// The UI text's character height in pixels at scale 1 (as a LOGFONT's negative lfHeight; Windows: the system's message
// font), for the next loadFonts: the UI face's fonts are drawn so that the kit's UI size (15 px) has it. 0 (the
// default): the kit's sizes as they are.
void setUiFontHeight(int emPx);
// The game's font (a TrueType file's bytes) for Face::Game, after loadFonts and not in a paint. False: no font could be read.
bool setGameFont(std::vector<unsigned char> file);

// The files built into the program (on Windows its RCDATA resources, so that StarDraft 2.exe is one file): for a UTF-8
// path that has no file, its bytes (they stay valid while the program runs) and their size, or {nullptr, 0}. The
// fonts, the icon atlases and the resource icons read them when the file is not there. Null (the default): none.
using EmbeddedFile = std::pair<const void*, size_t> (*)(const std::string& path);
void setEmbeddedFiles(EmbeddedFile files);
// The bytes of a file beside the program or built into it (a UTF-8 path); empty: there is none.
std::vector<unsigned char> programFile(const std::string& path);

// The UI icon atlases (atlas-16.png, atlas-20.png, atlas-24.png, atlas-32.png in dir, and for the large icons at a
// high scale atlas-40.png, atlas-48.png and atlas-64.png) uploaded to `device`. False when none is found.
// unloadIconAtlases() before the device goes.
bool loadIconAtlases(SDL_GPUDevice* device, const std::string& dir);
void unloadIconAtlases();
// The UI icon `icon` of the atlas of `size` (atlas-<size>.png in the loadIconAtlases folder) as a cursor's picture: the
// shape in black with a white edge, so that it shows on light and dark ground. Null when the atlas is not there.
SDL_Surface* iconCursorSurface(int icon, int size);
// The size of the atlas cell that Canvas::icon draws `icon` from when it is asked for `px` pixels (0: no atlas has it):
// a snapshot's check that the icons are sharp at the scale.
int iconAtlasCell(int icon, int px);
// The program's own picture `id` (Canvas::resourceIcon; 1: the app icon) from an .ico (its largest PNG image) or a PNG
// file. False when it could not be read. unloadIconAtlases() releases its textures too.
bool loadResourceIcon(int id, const std::string& file);
// The window's icon (X11's _NET_WM_ICON: the task bar's and Alt+Tab's picture) from the picture `id` that
// loadResourceIcon read. False when there is none.
bool setWindowIcon(SDL_Window* window, int id);
// A canvas for measuring text outside a paint (a window's size for its text), in the fonts that loadFonts loaded. It
// draws nothing.
draw::Canvas& measuringCanvas();

// RGBA8 pixels (straight alpha, rows from the top) as a texture the GPU samples. Null on failure.
SDL_GPUTexture* uploadRgba(SDL_GPUDevice* device, int w, int h, const uint8_t* rgba);

// A bitmap as an image (draw::Image: for the views that take one, such as a list's icons): its texture, made or brought
// up to date now. The image is good while the bitmap is there and unchanged (the texture is the bitmap's own).
draw::Image imageOfBitmap(SDL_GPUDevice* device, draw::Bitmap& b);
// The bitmaps that have a texture now: how many, and their pixels' bytes (a test's memory line: --script stats).
void bitmapTextureStats(int& count, size_t& bytes);
// A frame begins (the host calls it before it records the windows' views).
void beginBitmapFrame();
// The bitmaps that went while the frame that drew them was not yet submitted (a snapshot's check: none should).
int bitmapsFreedInFrame();

// Text helpers: UTF-8 of a wide text (without control codes other than tab and line ends: they are not drawn), and the byte index after the code point at `i`.
std::string utf8Text(std::wstring_view w);
size_t utf8Next(const std::string& s, size_t i);

// The program's language: the canvas's text, its measures and the windows' titles go through the translator first. It
// returns false when the text has no translation (the text is drawn as it is). Null (the default): no translation.
using TextTranslator = bool (*)(std::wstring_view text, std::wstring& translated);
void setTextTranslator(TextTranslator translator);
// The text as the screen shows it: `t`, or its translation (kept in `buf`).
std::wstring_view uiText(std::wstring_view t, std::wstring& buf);
// (A symbol is a UI icon, Canvas::icon, never a font's glyph: docs/dev/PATTERNS.md. The characters of the private use
// area, U+E000 to U+F8FF, that the font does not have are not drawn: no missing-glyph box.)

class ImguiCanvas final : public draw::Canvas {
public:
    // Draws into `list` (made with ImGui::GetDrawListSharedData(), reset for the frame). `device` makes the textures.
    ImguiCanvas(ImDrawList& list, SDL_GPUDevice* device);

    void fill(draw::Rect r, draw::Color c, uint8_t alpha = 255) override;
    void roundBox(draw::Rect r, draw::Color fill, draw::Color line, float radius, int width = 1) override;
    void smoothRoundOutline(draw::Rect r, float radius, draw::Color line, float width = 1.0f) override;
    void smoothLine(PointF a, PointF b, draw::Color c, float width = 1.0f, uint8_t alpha = 255) override;
    void smoothFrame(PointF topLeft, float w, float h, draw::Color c, float width = 1.0f, uint8_t alpha = 255) override;
    void smoothArc(PointF topLeft, float w, float h, float startDeg, float sweepDeg, draw::Color c, float width = 1.0f) override;
    void fillQuads(const PointF* pts, int n, draw::Color fill, uint8_t alpha = 255) override;
    void smoothPolygon(const PointF* pts, int n, draw::Color fill) override;
    void smoothEllipse(PointF topLeft, float w, float h, draw::Color fill) override;
    void ellipse(draw::Rect r, draw::Color fill, draw::Color line) override;
    void ring(draw::Rect r, draw::Color line, int width = 1, draw::LineStyle style = draw::LineStyle::Solid) override;
    void frame(draw::Rect r, draw::Color line, int width = 1, draw::LineStyle style = draw::LineStyle::Solid) override;
    void line(int x0, int y0, int x1, int y1, draw::Color c, int width = 1, draw::LineStyle style = draw::LineStyle::Solid) override;
    void polyline(const draw::Point* pts, int n, draw::Color c, int width = 1, draw::LineStyle style = draw::LineStyle::Solid) override;
    void polygon(const draw::Point* pts, int n, draw::Color fill, draw::Color line = draw::kNone) override;

    void pushClip(draw::Rect r) override;
    void popClip() override;
    void pushView(draw::Rect r) override;
    void popView() override;

    void text(draw::Rect r, std::wstring_view t, draw::Color c, unsigned flags = draw::kMiddle) override;
    int measure(std::wstring_view t) override;
    // Each character at its own measured advance (measure() rounds each piece up: a run drawn whole would be narrower
    // than the rich field's units, and a gap would open after it).
    void textAt(draw::Point at, std::wstring_view t, draw::Color c) override;
    int measureAt(std::wstring_view t) override;  // (the sum of the characters' rounded advances, as textAt draws them)
    draw::Point measureBox(std::wstring_view t, int width, unsigned flags) override;
    draw::FontMetrics metrics() override;
    draw::Font setFont(draw::Font f) override;
    draw::Font font(const draw::FontDesc& d) override;

    void bitmap(draw::Bitmap& b, draw::Rect src, draw::Rect dst, bool smooth = false, uint8_t alpha = 255) override;
    void nearest(bool on) override;
    bool skin(const char* role, draw::Rect r) override;
    void toolSymbols(bool on) override { toolSymbols_ = on; }
    draw::Color symbol(draw::Color c) const override;
    void bitmapQuad(draw::Bitmap& b, const PointF* pts, const PointF* uv, uint8_t alpha = 255) override;

    void icon(draw::Rect r, int icon, draw::Color c, int px) override;
    void resourceIcon(draw::Rect r, int resourceId, int px) override;
    void fitted(const draw::Image& img, draw::Rect box) override;
    void externalImage(const void* gpuTexture, draw::Rect dst) override;

private:
    struct Saved {
        ImVec2 origin;
    };
    ImVec2 at(float x, float y) const { return ImVec2(origin_.x + x, origin_.y + y); }

    ImDrawList* dl_;
    SDL_GPUDevice* dev_;
    const FontEntry* cur_;
    ImVec2 origin_{0, 0};
    bool toolSymbols_ = false;
    std::vector<Saved> stack_;  // what popClip and popView restore
};

}  // namespace stardraft::kit_sdl
