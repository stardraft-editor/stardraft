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

constexpr int kRainbow[] = {0x08, 0x11, 0x17, 0x07, 0x1F, 0x1C, 0x10};

// What a line shows: the letters from `hide` are hidden, `edge` letters before them have the far color and `edge` before
// those the near one; the letters from `from` to before `to` have `color`. With `words`, `hide` counts words. With `noise`,
// the letters from `hide` are other letters, which change with its number. The cursor: 1 hidden (it keeps its place), 2 shown.
struct Step {
    int hide = kAll, edge = 0, from = 0, to = 0, color = 0;
    bool words = false;
    int noise = 0, phase = 0, cursor = 0;
};
std::string draw(const std::string& text, const TextFx& fx, const Step& s, int letters) {
    const int near = fx.colors & 0xFF, far = fx.colors >> 8 & 0xFF, band = letters / 10 + 1;  // (up to 11 color codes: a line has room for 218 bytes)
    std::string out;
    int own = 2, at = 0, i = 0, word = -1, mix = s.noise * 37;
    bool gone = false, space = true, skip = false, cursor = s.cursor != 0;
    for (const char ch : text) {
        const unsigned char b = static_cast<unsigned char>(ch);
        if (b < 32) {
            if (b == 0x12 || b == 0x13) out += ch;
            else own = b;
            continue;
        }
        if (b >= 0x80 && b < 0xC0) {
            if (!skip) out += ch;
            continue;
        }
        skip = false;
        if (b != ' ' && space) ++word;
        space = b == ' ';
        char show = ch;
        if (!gone) {
            int code = own;
            if (fx.hold == TextFx::Gradient) code = int(fx.shades >> (i * 4 / letters * 8) & 0xFF);
            if (fx.hold == TextFx::Wave) {
                const int k = (i / band + 5 * s.phase) % 6;
                code = int(fx.shades >> ((k > 3 ? 6 - k : k) * 8) & 0xFF);
            }
            if (fx.hold == TextFx::Rainbow) code = kRainbow[(i / band + 6 * s.phase) % 7];
            mix += 41 + i;
            if (s.noise && i >= s.hide) {
                code = far;
                if (b != ' ') show = char(33 + mix % 90), skip = true;
            } else if ((s.words ? word : i) >= s.hide) {
                if (s.cursor == 2) {
                    if (!at) out += char(own);
                    out += '_', cursor = false;
                }
                code = kHidden, gone = true;
            } else if (s.edge && i + s.edge >= s.hide) code = far;
            else if (s.edge && i + 2 * s.edge >= s.hide) code = near;
            else if (i >= s.from && i < s.to) code = s.color;
            if (code != at) out += char(at = code);
            ++i;
        }
        out += show;
    }
    if (cursor) {
        if (s.cursor == 1 && !gone) out += char(kHidden);
        out += '_';
    }
    return out;
}
}  // namespace

int textFxIn(const std::string& name) {
    static const std::pair<const char*, int> list[] = {{"fade", TextFx::Fade}, {"sweep", TextFx::Sweep}, {"type", TextFx::Type}, {"cursor", TextFx::Cursor}, {"words", TextFx::Words},
                                                       {"decode", TextFx::Decode}, {"flash", TextFx::Flash}, {"now", TextFx::Now}};
    return find(list, name);
}
int textFxOut(const std::string& name) { return name == "stays" ? TextFx::kStays : textFxIn(name); }
int textFxHold(const std::string& name) {
    static const std::pair<const char*, int> list[] = {{"still", TextFx::Still}, {"shine", TextFx::Shine}, {"pulse", TextFx::Pulse}, {"blink", TextFx::Blink}, {"gradient", TextFx::Gradient},
                                                       {"wave", TextFx::Wave}, {"rainbow", TextFx::Rainbow}};
    return find(list, name);
}
// (05 gray stays for the rest of a line in the game: it is only a far color, which nothing but hidden letters follows)
int textFxColors(const std::string& name) {
    static const std::pair<const char*, int> list[] = {{"gray", 0x04051E}, {"white", 0x040404}, {"fire", 0x170811}, {"ice", 0x1F0E1F}, {"green", 0x071807}, {"purple", 0x1B101E},
                                                       {"gold", 0x041517}, {"red", 0x1B1508}, {"blue", 0x1F0E1C}};
    return find(list, name);
}
unsigned textFxShades(const std::string& name) {
    static const std::pair<const char*, unsigned> list[] = {{"gray", 0x1E021604}, {"white", 0x04040404}, {"fire", 0x08111719}, {"ice", 0x0E1C1F04}, {"green", 0x1D180719}, {"purple", 0x101E0204},
                                                            {"gold", 0x15111719}, {"red", 0x1508111B}, {"blue", 0x0E1C1F1E}};
    for (const auto& [n, v] : list)
        if (name == n) return v;
    return 0;
}

std::string textFxFrame(const std::string& text, const TextFx& fx, int frame) {
    int letters = 0, words = 0;
    bool space = true;
    for (const char ch : text) {
        const unsigned char b = static_cast<unsigned char>(ch);
        if (b < 32 || (b & 0xC0) == 0x80) continue;
        ++letters;
        if (b != ' ' && space) ++words;
        space = b == ' ';
    }
    const int near = fx.colors & 0xFF, far = fx.colors >> 8 & 0xFF, shine = fx.colors >> 16 & 0xFF;
    const int in = fx.in == TextFx::Now ? 0 : std::max(0, fx.frames), out = fx.out == TextFx::Now ? 0 : std::max(0, fx.frames);
    Step s;
    s.phase = frame / 3 % 42;
    s.cursor = fx.in == TextFx::Cursor || fx.out == TextFx::Cursor;
    int kind = TextFx::Now, t = 0;  // t: how much of it shows, of fx.frames
    if (frame < in) {
        kind = fx.in, t = frame;
    } else if (fx.out == TextFx::kStays || frame - in < fx.stay) {
        const int k = frame - in;
        if (fx.hold == TextFx::Shine) s.from = k % (letters + 30), s.to = s.from + 3, s.color = shine;
        if (fx.hold == TextFx::Pulse)
            if (const int step = k / 6 % 4) s.to = kAll, s.color = step == 2 ? far : near;
        if (fx.hold == TextFx::Blink && k / 12 % 2) s.hide = 0;
        if (fx.in == TextFx::Cursor && s.hide && k / 12 % 2 == 0) s.cursor = 2;
    } else {
        if (frame - in - fx.stay >= out) return "";
        kind = fx.out, t = out - 1 - (frame - in - fx.stay);
    }
    if (kind == TextFx::Fade) s.to = kAll, s.color = t * 2 < fx.frames ? far : near;
    if (kind == TextFx::Type || kind == TextFx::Cursor || kind == TextFx::Decode) s.hide = letters * t / fx.frames;
    if (kind == TextFx::Cursor) s.cursor = 2;
    if (kind == TextFx::Decode) s.noise = frame / 2 % 1000 + 1;
    if (kind == TextFx::Words) s.words = true, s.hide = words * t / fx.frames + 1;
    if (kind == TextFx::Flash) s.hide = t * 6 / fx.frames % 2 ? kAll : 0;
    if (kind == TextFx::Sweep) s.edge = letters / 8 + 2, s.hide = (letters + 2 * s.edge) * t / fx.frames;
    return draw(text, fx, s, letters);
}

std::string textFxDeclarations(int room) {
    std::string out = R"eps(// Texts with an effect. Each computer has its own: what a line shows is a picture only, nothing of it goes into the game
const sd_tfxNew = Db(ROOM);  // the block's text, with its values
const sd_tfxText = Db(2816);  // the text of each of the 11 message lines (256 bytes), and the line as it shows now
const sd_tfxLine = Db(2816);
const sd_tfxPart = EUDArray(11);  // 0 no text, 1 it comes, 2 it shows, 3 it goes
const sd_tfxFrom = EUDArray(11);  // the game frame at which this part began
const sd_tfxIn = EUDArray(11);
const sd_tfxHold = EUDArray(11);
const sd_tfxOut = EUDArray(11);
const sd_tfxColors = EUDArray(11);
const sd_tfxShades = EUDArray(11);  // a gradient's four colors, the first one in the low byte
const sd_tfxRainbow = EUDArray(list(0x08, 0x11, 0x17, 0x07, 0x1F, 0x1C, 0x10));
const sd_tfxFrames = EUDArray(11);
const sd_tfxStay = EUDArray(11);
const sd_tfxLetters = EUDArray(11);
const sd_tfxWords = EUDArray(11);
const sd_tfxPlace = EUDArray(11);  // 1: the line keeps a place for the cursor (also when Hide changes how the text goes)
const sd_tfxDrawn = EUDArray(11);  // the step that sd_tfxLine has
const sd_tfxDrawnMore = EUDArray(11);
var sd_tfxByWord = 0;  // for sd_tfxDraw: 1 when it hides whole words
var sd_tfxNoise = 0;  // not 0: other letters, which change with this number, in place of hidden ones
var sd_tfxPhase = 0;  // where the moving colors are
var sd_tfxCursor = 0;  // 1 hidden (it keeps its place), 2 shown
const sd_tfxReader = EUDByteReader();
const sd_tfxWriter = EUDByteWriter();
var sd_tfxTop = 0;  // the game's first message line, as it was in the cycle before
var sd_tfxCount = 0;  // the lines that have a text
function sd_tfxHere() {  // 1 on the computer of the current player
    if (getcurpl() == getuserplayerid()) return 1;
    return 0;
}
function sd_tfxMove() {  // a new chat message moves the lines up: the texts that moved with them go from their old places
    const top = dwread_epd(EPD(0x640B58));
    if (top == sd_tfxTop) return;
    const up = (top + 11 - sd_tfxTop) % 11;
    sd_tfxTop = top;
    for (var line = 0; line < 11; line++) {
        if (sd_tfxPart[line] != 0 && line >= up) printAllAt(line - up, "\x0D");
    }
}
function sd_tfxStop(here, line) {  // another text takes the line
    if (here == 0) return;
    sd_tfxMove();
    if (sd_tfxPart[line] != 0) sd_tfxCount -= 1;
    sd_tfxPart[line] = 0;
}
function sd_tfxStopAll(here) {
    for (var line = 0; line < 11; line++) sd_tfxStop(here, line);
}
function sd_tfxShow(here, line, come, hold, out, colors, shades, frames, stay) {  // sd_tfxNew on a line (here: 1 on the computers that show it)
    if (here == 0) return;
    sd_tfxMove();
    if (sd_tfxPart[line] == 0) sd_tfxCount += 1;
    sd_tfxReader.seekepd(EPD(sd_tfxNew));
    sd_tfxWriter.seekepd(EPD(sd_tfxText) + 64 * line);
    var letters = 0;
    var words = 0;
    var space = 1;
    for (var n = 0; n < 200;) {
        const b = sd_tfxReader.readbyte();
        if (b == 0) break;
        if (b == 0x0D) continue;  // (eudplib fills up a value with these)
        if (n >= 196 && (b < 0x80 || b >= 0xC0)) break;  // (the line is full: no half letter)
        sd_tfxWriter.writebyte(b);
        n += 1;
        if (b >= 32 && (b < 0x80 || b >= 0xC0)) {
            letters += 1;
            if (b == 32) space = 1;
            else {
                if (space == 1) words += 1;
                space = 0;
            }
        }
    }
    sd_tfxWriter.writebyte(0);
    sd_tfxWriter.flushdword();
    if (frames == 0) frames = 1;
    sd_tfxLetters[line] = letters;
    sd_tfxWords[line] = words;
    sd_tfxPlace[line] = 0;
    if (come == 5 || out == 5) sd_tfxPlace[line] = 1;
    sd_tfxIn[line] = come;
    sd_tfxHold[line] = hold;
    sd_tfxOut[line] = out;
    sd_tfxColors[line] = colors;
    sd_tfxShades[line] = shades;
    sd_tfxFrames[line] = frames;
    sd_tfxStay[line] = stay;
    sd_tfxDrawn[line] = -1;
    sd_tfxFrom[line] = getgametick();
    if (come == 3) sd_tfxPart[line] = 2;
    else sd_tfxPart[line] = 1;
}
function sd_tfxHide(here, line, out, frames) {  // the text on a line goes now
    if (here == 0) return;
    sd_tfxMove();
    if (sd_tfxPart[line] == 0) {
        printAllAt(line, "\x0D");
        return;
    }
    if (sd_tfxPart[line] == 3) return;
    if (frames == 0) frames = 1;
    const tick = getgametick();
    var left = 0;  // the frames of the way out that are over: a text that was still coming goes from where it was
    if (sd_tfxPart[line] == 1) {
        var gone = sd_tfxFrom[line];
        gone = tick - gone;
        var all = sd_tfxFrames[line];
        if (gone < all) left = frames - 1 - gone * frames / all;
    }
    if (out == 5) sd_tfxPlace[line] = 1;
    sd_tfxDrawn[line] = -1;
    sd_tfxOut[line] = out;
    sd_tfxFrames[line] = frames;
    sd_tfxFrom[line] = tick - left;
    sd_tfxPart[line] = 3;
}
function sd_tfxDraw(line, hide, edge, first, last, color) {  // the line's text with the color codes of this step, in sd_tfxLine
    var drawn = hide + first * 1024 + color * 0x100000;
    if (last == 1000) drawn += 0x80000;
    const more = sd_tfxPhase + sd_tfxCursor * 64 + sd_tfxByWord * 256 + sd_tfxNoise * 512;
    if (sd_tfxDrawn[line] == drawn && sd_tfxDrawnMore[line] == more) return;
    sd_tfxDrawn[line] = drawn;
    sd_tfxDrawnMore[line] = more;
    var near = sd_tfxColors[line];
    const far = (near >> 8) & 0xFF;
    near = near & 0xFF;
    const letters = sd_tfxLetters[line];
    const band = letters / 10 + 1;  // (up to 11 color codes: a line has room for 218 bytes)
    const paint = sd_tfxHold[line];  // 3 gradient, 4 wave, 5 rainbow
    const shades = sd_tfxShades[line];
    var k = 0;  // the color of the letters now, and how many more have it
    var left = band;
    if (paint == 4) k = (5 * sd_tfxPhase) % 6;
    if (paint == 5) k = (6 * sd_tfxPhase) % 7;
    var own = 2;
    var at = 0;
    var i = 0;
    var gone = 0;
    var word = 0;
    var space = 1;
    var skip = 0;
    var mix = sd_tfxNoise * 37;
    var cursor = sd_tfxCursor;
    sd_tfxReader.seekepd(EPD(sd_tfxText) + 64 * line);
    sd_tfxWriter.seekepd(EPD(sd_tfxLine) + 64 * line);
    while (1) {
        var b = sd_tfxReader.readbyte();
        if (b == 0) break;
        if (b < 32) {
            if (b == 0x12 || b == 0x13) sd_tfxWriter.writebyte(b);
            else own = b;
            continue;
        }
        if (b >= 0x80 && b < 0xC0) {
            if (skip == 0) sd_tfxWriter.writebyte(b);
            continue;
        }
        skip = 0;
        if (b == 32) space = 1;
        else {
            if (space == 1) word += 1;  // (from 1)
            space = 0;
        }
        if (gone == 0) {
            var code = own;
            if (paint == 3) code = (shades >> (i * 4 / letters * 8)) & 0xFF;
            else if (paint == 4 || paint == 5) {
                if (left == 0) {
                    left = band;
                    k += 1;
                    if (k == paint + 2) k = 0;
                }
                left -= 1;
                if (paint == 5) code = sd_tfxRainbow[k];
                else if (k > 3) code = (shades >> ((6 - k) * 8)) & 0xFF;
                else code = (shades >> (k * 8)) & 0xFF;
            }
            var past = 0;
            if (sd_tfxByWord == 1) {
                if (word > hide) past = 1;
            } else if (i >= hide) past = 1;
            mix += 41 + i;
            if (past == 1 && sd_tfxNoise != 0) {
                code = far;
                if (b != 32) {
                    b = 33 + mix % 90;
                    skip = 1;
                }
            } else if (past == 1) {
                if (cursor == 2) {
                    if (at == 0) sd_tfxWriter.writebyte(own);
                    sd_tfxWriter.writebyte(0x5F);
                    cursor = 0;
                }
                code = 0x0B;
                gone = 1;
            } else if (edge != 0 && i + edge >= hide) code = far;
            else if (edge != 0 && i + 2 * edge >= hide) code = near;
            else if (i >= first && i < last) code = color;
            if (code != at) {
                sd_tfxWriter.writebyte(code);
                at = code;
            }
            i += 1;
        }
        sd_tfxWriter.writebyte(b);
    }
    if (cursor != 0) {
        if (cursor == 1 && gone == 0) sd_tfxWriter.writebyte(0x0B);
        sd_tfxWriter.writebyte(0x5F);
    }
    sd_tfxWriter.writebyte(0);
    sd_tfxWriter.flushdword();
}
function sd_tfxCycle() {
    const tick = getgametick();
    sd_tfxMove();
    for (var line = 0; line < 11; line++) {
        var part = sd_tfxPart[line];
        if (part == 0) continue;
        var frames = sd_tfxFrames[line];
        var t = sd_tfxFrom[line];
        t = tick - t;
        var kind = sd_tfxIn[line];
        if (part == 1 && t >= frames) {
            part = 2;
            sd_tfxFrom[line] = tick;
            t = 0;
        }
        var stay = sd_tfxStay[line];
        if (part == 2 && sd_tfxOut[line] != 4 && t >= stay) {
            part = 3;
            sd_tfxFrom[line] = tick;
            t = 0;
        }
        if (part == 3) {
            kind = sd_tfxOut[line];
            if (kind == 3 || t >= frames) {
                printAllAt(line, "\x0D");
                sd_tfxPart[line] = 0;
                sd_tfxCount -= 1;
                continue;
            }
            t = frames - 1 - t;
        }
        sd_tfxPart[line] = part;
        var letters = sd_tfxLetters[line];
        var colors = sd_tfxColors[line];
        sd_tfxByWord = 0;
        sd_tfxNoise = 0;
        sd_tfxPhase = 0;
        sd_tfxCursor = 0;
        if (sd_tfxHold[line] == 4 || sd_tfxHold[line] == 5) sd_tfxPhase = (tick / 3) % 42;
        sd_tfxCursor = sd_tfxPlace[line];
        if (part == 2) {
            var all = 1000;
            var first = 0;
            var last = 0;
            var color = 0;
            if (sd_tfxHold[line] == 1) {
                first = t % (letters + 30);
                last = first + 3;
                color = colors >> 16;
            } else if (sd_tfxHold[line] == 2) {
                const step = (t / 6) % 4;
                if (step != 0) {
                    last = 1000;
                    color = colors & 0xFF;
                    if (step == 2) color = (colors >> 8) & 0xFF;
                }
            } else if (sd_tfxHold[line] == 6 && (t / 12) % 2 == 1) all = 0;
            if (sd_tfxIn[line] == 5 && all != 0 && (t / 12) % 2 == 0) sd_tfxCursor = 2;
            sd_tfxDraw(line, all, 0, first, last, color);
        } else if (kind == 0) {
            var shade = colors & 0xFF;
            if (t * 2 < frames) shade = (colors >> 8) & 0xFF;
            sd_tfxDraw(line, 1000, 0, 0, 1000, shade);
        } else if (kind == 1) {
            const edge = letters / 8 + 2;
            sd_tfxDraw(line, (letters + 2 * edge) * t / frames, edge, 0, 0, 0);
        } else if (kind == 6) {
            sd_tfxByWord = 1;
            sd_tfxDraw(line, sd_tfxWords[line] * t / frames + 1, 0, 0, 0, 0);
        } else if (kind == 8) {
            if ((t * 6 / frames) % 2 == 1) sd_tfxDraw(line, 1000, 0, 0, 0, 0);
            else sd_tfxDraw(line, 0, 0, 0, 0, 0);
        } else {
            if (kind == 5) sd_tfxCursor = 2;
            if (kind == 7) sd_tfxNoise = (tick / 2) % 1000 + 1;
            sd_tfxDraw(line, letters * t / frames, 0, 0, 0, 0);
        }
        printAllAt(line, "{:t}", EPD(sd_tfxLine) + 64 * line);
    }
}
)eps";
    return out.replace(out.find("ROOM"), 4, std::to_string(std::max(1200, room)));
}

std::string textFxCycle() { return "    if (sd_tfxCount != 0) sd_tfxCycle();  // texts with an effect\n"; }

}  // namespace stardraft
