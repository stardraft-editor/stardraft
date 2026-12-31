#include "stardraft/trigger_text_fx.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace stardraft {

namespace {
constexpr int kHidden = 0x0B, kAll = 1000;  // (a line has fewer letters than kAll)

template <size_t N>
int find(const std::pair<const char*, int> (&list)[N], const std::string& name) {
    for (const auto& [n, v] : list)
        if (name == n) return v;
    return -1;
}

// What a line shows: the letters from `hide` are hidden, `edge` letters before them have the far color and `edge` before
// those the near one; the letters from `from` to before `to` have `color`.
struct Step {
    int hide = kAll, edge = 0, from = 0, to = 0, color = 0;
};
std::string draw(const std::string& text, const TextFx& fx, const Step& s) {
    const int near = fx.colors & 0xFF, far = fx.colors >> 8 & 0xFF;
    std::string out;
    int own = 2, at = -1, i = 0;
    bool gone = false;
    for (const char ch : text) {
        const unsigned char b = static_cast<unsigned char>(ch);
        if (b < 32) {
            if (b == 0x12 || b == 0x13) out += ch;
            else own = b;
            continue;
        }
        if (!gone && (b < 0x80 || b >= 0xC0)) {
            const int code = i >= s.hide ? kHidden : i + s.edge >= s.hide ? far : i + 2 * s.edge >= s.hide ? near : i >= s.from && i < s.to ? s.color : own;
            gone = i >= s.hide;
            if (code != at) out += char(at = code);
            ++i;
        }
        out += ch;
    }
    return out;
}
}  // namespace

int textFxIn(const std::string& name) {
    static const std::pair<const char*, int> list[] = {{"fade", TextFx::Fade}, {"sweep", TextFx::Sweep}, {"type", TextFx::Type}, {"now", TextFx::Now}};
    return find(list, name);
}
int textFxOut(const std::string& name) { return name == "stays" ? TextFx::kStays : textFxIn(name); }
int textFxHold(const std::string& name) {
    static const std::pair<const char*, int> list[] = {{"still", TextFx::Still}, {"shine", TextFx::Shine}, {"pulse", TextFx::Pulse}};
    return find(list, name);
}
// (05 gray stays for the rest of a line in the game: it is only a far color, which nothing but hidden letters follows)
int textFxColors(const std::string& name) {
    static const std::pair<const char*, int> list[] = {{"gray", 0x04051E}, {"white", 0x040404}, {"fire", 0x170811}, {"ice", 0x1F0E1F}, {"green", 0x071807}, {"purple", 0x1B101E}};
    return find(list, name);
}

std::string textFxFrame(const std::string& text, const TextFx& fx, int frame) {
    int letters = 0;
    for (const char ch : text) letters += static_cast<unsigned char>(ch) >= 32 && (static_cast<unsigned char>(ch) & 0xC0) != 0x80;
    const int near = fx.colors & 0xFF, far = fx.colors >> 8 & 0xFF, shine = fx.colors >> 16 & 0xFF;
    const int in = fx.in == TextFx::Now ? 0 : std::max(0, fx.frames), out = fx.out == TextFx::Now ? 0 : std::max(0, fx.frames);
    Step s;
    int kind = TextFx::Now, t = 0;  // t: how much of it shows, of fx.frames
    if (frame < in) {
        kind = fx.in, t = frame;
    } else if (fx.out == TextFx::kStays || frame - in < fx.stay) {
        const int k = frame - in;
        if (fx.hold == TextFx::Shine) s.from = k % (letters + 30), s.to = s.from + 3, s.color = shine;
        if (fx.hold == TextFx::Pulse)
            if (const int step = k / 6 % 4) s.to = kAll, s.color = step == 2 ? far : near;
    } else {
        if (frame - in - fx.stay >= out) return "";
        kind = fx.out, t = out - 1 - (frame - in - fx.stay);
    }
    if (kind == TextFx::Fade) s.to = kAll, s.color = t * 2 < fx.frames ? far : near;
    if (kind == TextFx::Type) s.hide = letters * t / fx.frames;
    if (kind == TextFx::Sweep) s.edge = letters / 8 + 2, s.hide = (letters + 2 * s.edge) * t / fx.frames;
    return draw(text, fx, s);
}

std::string textFxDeclarations(int room) {
    std::string out = R"eps(// Texts with an effect. Each computer has its own: what a line shows is a picture only, nothing of it goes into the game
const sd_fxNew = Db(ROOM);  // the block's text, with its values
const sd_fxText = Db(2816);  // the text of each of the 11 message lines (256 bytes), and the line as it shows now
const sd_fxLine = Db(2816);
const sd_fxPart = EUDArray(11);  // 0 no text, 1 it comes, 2 it shows, 3 it goes
const sd_fxFrom = EUDArray(11);  // the game frame at which this part began
const sd_fxIn = EUDArray(11);
const sd_fxHold = EUDArray(11);
const sd_fxOut = EUDArray(11);
const sd_fxColors = EUDArray(11);
const sd_fxFrames = EUDArray(11);
const sd_fxStay = EUDArray(11);
const sd_fxLetters = EUDArray(11);
const sd_fxDrawn = EUDArray(11);  // the step that sd_fxLine has
const sd_fxReader = EUDByteReader();
const sd_fxWriter = EUDByteWriter();
var sd_fxTop = 0;  // the game's first message line, as it was in the cycle before
var sd_fxCount = 0;  // the lines that have a text
function sd_fxHere() {  // 1 on the computer of the current player
    if (getcurpl() == getuserplayerid()) return 1;
    return 0;
}
function sd_fxMove() {  // a new chat message moves the lines up: the texts that moved with them go from their old places
    const top = dwread_epd(EPD(0x640B58));
    if (top == sd_fxTop) return;
    const up = (top + 11 - sd_fxTop) % 11;
    sd_fxTop = top;
    for (var line = 0; line < 11; line++) {
        if (sd_fxPart[line] != 0 && line >= up) printAllAt(line - up, "\x0D");
    }
}
function sd_fxStop(here, line) {  // another text takes the line
    if (here == 0) return;
    sd_fxMove();
    if (sd_fxPart[line] != 0) sd_fxCount -= 1;
    sd_fxPart[line] = 0;
}
function sd_fxStopAll(here) {
    for (var line = 0; line < 11; line++) sd_fxStop(here, line);
}
function sd_fxShow(here, line, come, hold, out, colors, frames, stay) {  // sd_fxNew on a line (here: 1 on the computers that show it)
    if (here == 0) return;
    sd_fxMove();
    if (sd_fxPart[line] == 0) sd_fxCount += 1;
    sd_fxReader.seekepd(EPD(sd_fxNew));
    sd_fxWriter.seekepd(EPD(sd_fxText) + 64 * line);
    var letters = 0;
    for (var n = 0; n < 200;) {
        const b = sd_fxReader.readbyte();
        if (b == 0) break;
        if (b == 0x0D) continue;  // (eudplib fills up a value with these)
        if (n >= 196 && (b < 0x80 || b >= 0xC0)) break;  // (the line is full: no half letter)
        sd_fxWriter.writebyte(b);
        n += 1;
        if (b >= 32 && (b < 0x80 || b >= 0xC0)) letters += 1;
    }
    sd_fxWriter.writebyte(0);
    sd_fxWriter.flushdword();
    if (frames == 0) frames = 1;
    sd_fxLetters[line] = letters;
    sd_fxIn[line] = come;
    sd_fxHold[line] = hold;
    sd_fxOut[line] = out;
    sd_fxColors[line] = colors;
    sd_fxFrames[line] = frames;
    sd_fxStay[line] = stay;
    sd_fxDrawn[line] = -1;
    sd_fxFrom[line] = getgametick();
    if (come == 3) sd_fxPart[line] = 2;
    else sd_fxPart[line] = 1;
}
function sd_fxHide(here, line, out, frames) {  // the text on a line goes now
    if (here == 0) return;
    sd_fxMove();
    if (sd_fxPart[line] == 0) {
        printAllAt(line, "\x0D");
        return;
    }
    if (sd_fxPart[line] == 3) return;
    if (frames == 0) frames = 1;
    const tick = getgametick();
    var left = 0;  // the frames of the way out that are over: a text that was still coming goes from where it was
    if (sd_fxPart[line] == 1) {
        var gone = sd_fxFrom[line];
        gone = tick - gone;
        var all = sd_fxFrames[line];
        if (gone < all) left = frames - 1 - gone * frames / all;
    }
    sd_fxOut[line] = out;
    sd_fxFrames[line] = frames;
    sd_fxFrom[line] = tick - left;
    sd_fxPart[line] = 3;
}
function sd_fxDraw(line, hide, edge, first, last, color) {  // the line's text with the color codes of this step, in sd_fxLine
    var drawn = hide + first * 1024 + color * 0x100000;
    if (last == 1000) drawn += 0x80000;
    if (sd_fxDrawn[line] == drawn) return;
    sd_fxDrawn[line] = drawn;
    var near = sd_fxColors[line];
    const far = (near >> 8) & 0xFF;
    near = near & 0xFF;
    var own = 2;
    var at = 0;
    var i = 0;
    var gone = 0;
    sd_fxReader.seekepd(EPD(sd_fxText) + 64 * line);
    sd_fxWriter.seekepd(EPD(sd_fxLine) + 64 * line);
    while (1) {
        const b = sd_fxReader.readbyte();
        if (b == 0) break;
        if (b < 32) {
            if (b == 0x12 || b == 0x13) sd_fxWriter.writebyte(b);
            else own = b;
            continue;
        }
        if (gone == 0 && (b < 0x80 || b >= 0xC0)) {
            var code = own;
            if (i >= hide) {
                code = 0x0B;
                gone = 1;
            } else if (i + edge >= hide) code = far;
            else if (i + 2 * edge >= hide) code = near;
            else if (i >= first && i < last) code = color;
            if (code != at) {
                sd_fxWriter.writebyte(code);
                at = code;
            }
            i += 1;
        }
        sd_fxWriter.writebyte(b);
    }
    sd_fxWriter.writebyte(0);
    sd_fxWriter.flushdword();
}
function sd_fxCycle() {
    const tick = getgametick();
    sd_fxMove();
    for (var line = 0; line < 11; line++) {
        var part = sd_fxPart[line];
        if (part == 0) continue;
        var frames = sd_fxFrames[line];
        var t = sd_fxFrom[line];
        t = tick - t;
        var kind = sd_fxIn[line];
        if (part == 1 && t >= frames) {
            part = 2;
            sd_fxFrom[line] = tick;
            t = 0;
        }
        var stay = sd_fxStay[line];
        if (part == 2 && sd_fxOut[line] != 4 && t >= stay) {
            part = 3;
            sd_fxFrom[line] = tick;
            t = 0;
        }
        if (part == 3) {
            kind = sd_fxOut[line];
            if (kind == 3 || t >= frames) {
                printAllAt(line, "\x0D");
                sd_fxPart[line] = 0;
                sd_fxCount -= 1;
                continue;
            }
            t = frames - 1 - t;
        }
        sd_fxPart[line] = part;
        var letters = sd_fxLetters[line];
        var colors = sd_fxColors[line];
        if (part == 2) {
            var first = 0;
            var last = 0;
            var color = 0;
            if (sd_fxHold[line] == 1) {
                first = t % (letters + 30);
                last = first + 3;
                color = colors >> 16;
            } else if (sd_fxHold[line] == 2) {
                const step = (t / 6) % 4;
                if (step != 0) {
                    last = 1000;
                    color = colors & 0xFF;
                    if (step == 2) color = (colors >> 8) & 0xFF;
                }
            }
            sd_fxDraw(line, 1000, 0, first, last, color);
        } else if (kind == 0) {
            var shade = colors & 0xFF;
            if (t * 2 < frames) shade = (colors >> 8) & 0xFF;
            sd_fxDraw(line, 1000, 0, 0, 1000, shade);
        } else if (kind == 1) {
            const edge = letters / 8 + 2;
            sd_fxDraw(line, (letters + 2 * edge) * t / frames, edge, 0, 0, 0);
        } else {
            sd_fxDraw(line, letters * t / frames, 0, 0, 0, 0);
        }
        printAllAt(line, "{:t}", EPD(sd_fxLine) + 64 * line);
    }
}
)eps";
    return out.replace(out.find("ROOM"), 4, std::to_string(std::max(1200, room)));
}

std::string textFxCycle() { return "    if (sd_fxCount != 0) sd_fxCycle();  // texts with an effect\n"; }

}  // namespace stardraft
