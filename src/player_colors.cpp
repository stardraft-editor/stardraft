#include "stardraft/player_colors.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <map>
#include <regex>

#include "stardraft/editor.h"

namespace stardraft {

namespace {

constexpr int kFirst = 14;  // (the numbers before it and from 200 on have other colors on other tilesets, or move)
constexpr uint32_t kColors[] = {
    0x3A003A, 0x190019, 0x2C2418, 0x482414, 0x5C2C14, 0x703014, 0x683C24, 0x7C4018, 0x784C2C, 0xA80808, 0x8C5430, 0x846044,
    0xA0541C, 0xC44C18, 0xBC6824, 0xB4703C, 0xD06420, 0xDC9434, 0xE09454, 0xECC454, 0x344428, 0x406C3C, 0x486C50, 0x4C8050,
    0x508C5C, 0x5CA078, 0x000018, 0x001034, 0x000850, 0x243448, 0x304054, 0x14347C, 0x344C6C, 0x405874, 0x48688C, 0x00709C,
    0x5880A4, 0x4068D4, 0x18ACB8, 0x2424FC, 0x6494BC, 0x70A8CC, 0x8CC0D8, 0x94DCF4, 0xACDCE8, 0xACFCFC, 0xCCF8F8, 0xFCFC00,
    0xF4E490, 0xFCFCC0, 0x0C0C0C, 0x181410, 0x1C1C20, 0x282830, 0x383024, 0x383C44, 0x4C4030, 0x4C4C4C, 0x5C5040, 0x585858,
    0x686868, 0x78846C, 0x68946C, 0x74A47C, 0x98948C, 0x90B894, 0x98C4A8, 0xB0B0B0, 0xACCCB0, 0xC4C0BC, 0xCCE0D0, 0xF0F0F0,
    0x1C1008, 0x28180C, 0x341008, 0x34200C, 0x381020, 0x342820, 0x443408, 0x483018, 0x600000, 0x542820, 0x504014, 0x5C5414,
    0x840404, 0x684C34, 0x7C3830, 0x706420, 0x7C5050, 0xA4341C, 0x946C00, 0x985C40, 0x8C8034, 0x987454, 0xB85444, 0xB09018,
    0xB0745C, 0xF40404, 0xC87854, 0xFC6854, 0xE0A484, 0xFC9468, 0xFCCC2C, 0x10FC18, 0x0C0020, 0x1C1C2C, 0x24244C, 0x282C68,
    0x2C3084, 0x2018B8, 0x343CAC, 0x686894, 0x6490FC, 0x7CACFC, 0x00E4FC, 0x9C9040, 0xA89454, 0xBCA45C, 0xCCB860, 0xE8D880,
    0xECC4B0, 0xFCFC38, 0xFCFC7C, 0xFCFCA4, 0x080808, 0x101010, 0x181818, 0x282828, 0x343434, 0x4C3C38, 0x444444, 0x484858,
    0x585868, 0x746838, 0x78645C, 0x60607C, 0x847474, 0x84849C, 0xAC8C7C, 0xAC9894, 0x9090B8, 0xB8B8E8, 0xF88C14, 0x10543C,
    0x209070, 0x2CB494, 0x042064, 0x481C50, 0x083498, 0x683078, 0x88409C, 0x0C48CC, 0xBCB834, 0xDCDC3C, 0x100000, 0x240000,
    0x340000, 0x480000, 0x601804, 0x8C2808, 0xC81818, 0xE02C2C, 0xE82020, 0xE85014, 0xFC2020, 0xE87824, 0xF8AC3C, 0x001400,
    0x002800, 0x004400, 0x006400, 0x088008, 0x249824, 0x3C9C3C, 0x58B058, 0x68B868, 0x80C480, 0x94D494, 0x0C1424, 0x243C64,
    0x305084, 0x385C94, 0x4874B4, 0x5484C4, 0x6094D4, 0x78B4EC};

// The game's own player colors by their number in the palette (the first byte of each row of game\\tunit.pcx).
constexpr std::pair<int, const char*> kNamed[] = {{111, "Red"},    {165, "Blue"},  {159, "Teal"},         {164, "Purple"}, {156, "Orange"}, {19, "Brown"},
                                                  {84, "White"},   {135, "Yellow"}, {185, "Green"},       {136, "Pale yellow"}, {134, "Tan"}, {51, "Azure"}};
constexpr const char* kFamilies[] = {"Gray", "Red", "Orange", "Brown", "Yellow", "Olive", "Green", "Teal", "Blue", "Purple"};

int light(uint32_t c) { return int(c >> 16) * 3 + int(c >> 8 & 255) * 6 + int(c & 255); }
int distance(uint32_t a, uint32_t b) {
    const int r = int(a >> 16) - int(b >> 16), g = int(a >> 8 & 255) - int(b >> 8 & 255), l = int(a & 255) - int(b & 255);
    return 3 * r * r + 6 * g * g + l * l;
}
// How different two colors look (CIE L*a*b*): below 10 alike, above 20 another color. (RGB's distance makes magenta red.)
std::array<double, 3> labOf(uint32_t c) {
    const auto linear = [](uint32_t v) { const double x = v / 255.0; return x <= 0.04045 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4); };
    const auto f = [](double t) { return t > 0.008856 ? std::cbrt(t) : 7.787 * t + 16.0 / 116; };
    const double r = linear(c >> 16 & 255), g = linear(c >> 8 & 255), b = linear(c & 255);
    const double x = f((0.4124 * r + 0.3576 * g + 0.1805 * b) / 0.9505), y = f(0.2126 * r + 0.7152 * g + 0.0722 * b), z = f((0.0193 * r + 0.1192 * g + 0.9505 * b) / 1.089);
    return {116 * y - 16, 500 * (x - y), 200 * (y - z)};
}
double looks(uint32_t a, uint32_t b) {
    const auto p = labOf(a), q = labOf(b);
    return std::hypot(p[0] - q[0], p[1] - q[1], p[2] - q[2]);
}
int familyOf(uint32_t c) {
    const int r = int(c >> 16), g = int(c >> 8 & 255), b = int(c & 255), hi = std::max({r, g, b}), span = hi - std::min({r, g, b});
    if (span < 26 || span * 100 < hi * 18) return 0;
    const double k = 60.0 / span;
    double h = hi == r ? k * (g - b) : hi == g ? 120 + k * (b - r) : 240 + k * (r - g);
    if (h < 0) h += 360;
    if (h < 14 || h >= 330) return 1;
    if (h < 42) return hi >= 190 ? 2 : 3;
    if (h < 70) return hi >= 190 ? 4 : 5;
    if (h < 155) return 6;
    if (h < 190) return 7;
    return h < 252 ? 8 : 9;
}

std::vector<PaletteColor> makeColors() {
    std::vector<PaletteColor> out;
    for (const auto& [i, name] : kNamed) out.push_back({i, kColors[i - kFirst], name, kStandardColor});
    for (int i = kFirst; i < kFirst + int(std::size(kColors)); ++i) {
        const uint32_t c = kColors[i - kFirst];
        if (std::any_of(out.begin(), out.end(), [&](const PaletteColor& o) { return distance(o.rgb, c) < 500; })) continue;
        out.push_back({i, c, "", familyOf(c)});
    }
    std::stable_sort(out.begin(), out.end(), [](const PaletteColor& a, const PaletteColor& b) { return a.family != b.family ? a.family < b.family : a.family != kStandardColor && light(a.rgb) > light(b.rgb); });
    std::map<int, int> count;
    for (PaletteColor& c : out)
        if (c.name.empty()) c.name = std::string(kFamilies[c.family]) + " " + std::to_string(++count[c.family]);
    return out;
}

}  // namespace

const std::vector<PaletteColor>& paletteColors() {
    static const std::vector<PaletteColor> colors = makeColors();
    return colors;
}

const PaletteColor* paletteColor(int index) {
    for (const PaletteColor& c : paletteColors())
        if (c.index == index) return &c;
    return nullptr;
}

const PaletteColor& nearestPaletteColor(uint32_t rgb) {
    const auto& all = paletteColors();
    return *std::min_element(all.begin(), all.end(), [&](const PaletteColor& a, const PaletteColor& b) { return looks(a.rgb, rgb) < looks(b.rgb, rgb); });
}

bool changesPlayerColors(const std::string& code) {
    if (code.find("sd_playerColor(") != std::string::npos || code.find("sd_unitPaint(") != std::string::npos) return true;
    static const std::regex property(R"(\.(unitColor|minimapColor)\s*([-+*/%&|^]|<<|>>)?=(?!=))");
    if (std::regex_search(code, property)) return true;
    static const std::regex address(R"((\w+)\s*\(\s*(?:EPD\s*\(\s*)?0x0*(581d[0-9a-f]{2})\b)", std::regex::icase);
    for (std::sregex_iterator it(code.begin(), code.end(), address), end; it != end; ++it) {
        const std::string call = (*it)[1];
        const unsigned long at = std::stoul((*it)[2], nullptr, 16);
        const bool reads = call.find("read") != std::string::npos || call.rfind("Memory", 0) == 0 || call == "EPD";
        if (!reads && at >= 0x581D74 && at < 0x581DD6 + 12) return true;  // (0x581D74: the 4 bytes that Player 1's first is in)
    }
    return false;
}

std::string playerColorCode(const Editor& ed, bool triggers, const std::map<int, uint32_t>& pictures, std::vector<std::string>& notes) {
    notes.clear();
    std::string list;
    std::vector<std::string> says;
    const bool section = ed.chk().has("CRGB");  // (also one with only the colors that COLR has)
    bool custom = false;
    for (int p = 0; p < 8; ++p) {
        if (const auto it = pictures.find(p); it != pictures.end()) {  // (no one plays it: its own color does not show)
            const PaletteColor& n = nearestPaletteColor(it->second);
            list += "    (" + std::to_string(p) + ", " + std::to_string(n.index) + "),  # " + n.name + ", for the pictures\n";
            continue;
        }
        const Editor::PlayerColor c = ed.player(p).color;
        const std::string who = "Player " + std::to_string(p + 1);
        const bool rgb = c.kind == Editor::PlayerColor::Custom, id = c.kind == Editor::PlayerColor::Id;
        custom |= rgb;
        if (!rgb && !id) says.push_back(who + " does not get a random or chosen color, because this map has custom or changed player colors");
        if (!rgb && (!id || c.id >= Editor::kColorIds)) continue;
        // (Every player: the map's COLR can have another color than the section that goes.)
        const uint32_t want = rgb ? c.rgb : Editor::colorIdRgb(c.id);
        const PaletteColor& n = nearestPaletteColor(want);
        if (id && looks(n.rgb, want) >= 20)
            says.push_back(who + " is " + n.name + " in the game, not " + Editor::colorIdName(c.id) + ", because this map has custom or changed player colors");
        list += "    (" + std::to_string(p) + ", " + std::to_string(n.index) + "),  # " + n.name + "\n";
    }
    const char* const head = "# Generated by StarDraft from the player colors in Map properties. Do not edit: Build writes it again.\n";
    if (!custom && !(triggers && (section || !pictures.empty()))) {
        if (pictures.empty()) return std::string();
        std::array<uint8_t, 32> crgb = ed.colorTable();
        for (const auto& [p, rgb] : pictures) {
            const size_t at = size_t(p);
            crgb[3 * at] = uint8_t(rgb >> 16), crgb[3 * at + 1] = uint8_t(rgb >> 8), crgb[3 * at + 2] = uint8_t(rgb), crgb[24 + at] = Editor::PlayerColor::Custom;
        }
        std::string bytes;
        for (const uint8_t b : crgb) bytes += (bytes.empty() ? "" : ", ") + std::to_string(b);
        return head + ("# The colors of the project's effect pictures, for players that the map does not use.\n"
                       "from eudplib import GetChkTokenized\n\nGetChkTokenized().setsection(\"CRGB\", bytes([" + bytes + "]))\n");
    }
    notes = std::move(says);
    if (!pictures.empty()) {
        std::string who;
        for (const auto& [p, rgb] : pictures) who += (who.empty() ? "" : ", ") + std::to_string(p + 1);
        notes.push_back("Pictures have the nearest colors of the game's palette, because this map has custom or changed player colors");
        if (triggers) notes.push_back("Pictures use the player colors of these players: " + who + ". A trigger that changes them also changes the pictures");
    }
    return std::string(head) +
           "from eudplib import *\n\n"
           "# The game does not read the colors below when the map has this section.\n"
           "try:\n    GetChkTokenized().delsection(\"CRGB\")\nexcept KeyError:\n    pass\n\n"
           "COLORS = [  # player (Player 1 is 0), number in the palette\n" + list + "]\n\n\n"
           "def onPluginStart():\n"
           "    for player, color in COLORS:\n"
           "        f_bwrite(0x581D76 + 8 * player, color)  # units\n"
           "        f_bwrite(0x581DD6 + player, color)  # minimap\n";
}

}  // namespace stardraft
