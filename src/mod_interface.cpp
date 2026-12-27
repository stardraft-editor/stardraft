// The mouse cursors, the resource icons and the player colors of a mod (stardraft/mod_interface.h).
#include "stardraft/mod_interface.h"

#include <algorithm>
#include <cmath>

#include "stardraft/mod_files.h"

namespace stardraft {

namespace {
constexpr int kScales[3] = {4, 2, 1};
uint32_t u16(const Bytes& b, size_t at) { return uint32_t(b[at]) | uint32_t(b[at + 1]) << 8; }
}  // namespace

const std::vector<InterfacePicture>& interfacePictures() {
    static const std::vector<InterfacePicture> all = {
        {"Arrow", "cursor\\arrow", -1},
        {"Not allowed", "cursor\\illegal", -1},
        {"Selection box", "cursor\\drag", -1},
        {"Over own unit", "cursor\\magg", -1},
        {"Over neutral unit", "cursor\\magy", -1},
        {"Over enemy unit", "cursor\\magr", -1},
        {"Target", "cursor\\targn", -1},
        {"Target: own unit", "cursor\\targg", -1},
        {"Target: neutral unit", "cursor\\targy", -1},
        {"Target: enemy unit", "cursor\\targr", -1},
        {"Clock", "cursor\\time", -1},
        {"Scroll up", "cursor\\scrollu", -1},
        {"Scroll up and right", "cursor\\scrollur", -1},
        {"Scroll right", "cursor\\scrollr", -1},
        {"Scroll down and right", "cursor\\scrolldr", -1},
        {"Scroll down", "cursor\\scrolld", -1},
        {"Scroll down and left", "cursor\\scrolldl", -1},
        {"Scroll left", "cursor\\scrolll", -1},
        {"Scroll up and left", "cursor\\scrollul", -1},
        {"Minerals", "game\\icons", 0},
        {"Zerg gas", "game\\icons", 1},
        {"Terran gas", "game\\icons", 2},
        {"Protoss gas", "game\\icons", 3},
        {"Zerg supply", "game\\icons", 4},
        {"Terran supply", "game\\icons", 5},
        {"Protoss supply", "game\\icons", 6},
        {"Zerg energy", "game\\icons", 7},
        {"Terran energy", "game\\icons", 8},
        {"Protoss energy", "game\\icons", 9},
        {"Empty icon", "game\\icons", 10},
        {"Bars", "game\\icons", 11},
    };
    return all;
}
int interfaceCursors() {
    const auto& all = interfacePictures();
    return int(std::count_if(all.begin(), all.end(), [](const InterfacePicture& p) { return p.frame < 0; }));
}

// --- The pictures ---------------------------------------------------------------------------------------------------------------

std::string ModInterface::fileName(const std::string& file, int scale) { return (scale == 4 ? "" : scale == 2 ? "HD2\\" : "SD\\") + file + ".dds.grp"; }

bool ModInterface::gameFile(const std::string& file, int scale, DdsGrp& out, std::string& error) const {
    Bytes b;
    return game_.readFileOffThread(fileName(file, scale), b, error) && out.read(b, error);
}

ArtPicture ModInterface::picture(const DdsGrp& file, int frame) const {
    GameFilePicture p;
    std::string error;
    if (frame < 0 || frame >= int(file.frames.size())) return {};
    return gameFilePicture(game_, "frame.dds", file.frames[size_t(frame)].dds, 0, 0, p, error) ? std::move(p.picture) : ArtPicture{};
}

namespace {
bool sameFrame(const DdsGrp& a, const DdsGrp& b, size_t k) {
    return k < a.frames.size() && k < b.frames.size() && a.frames[k].width == b.frames[k].width && a.frames[k].height == b.frames[k].height && a.frames[k].dds == b.frames[k].dds;
}
bool putFrame(DdsGrp& file, int frame, const ArtPicture& picture, bool corner) {
    DdsGrp::Frame& f = file.frames[size_t(frame)];
    if (int64_t(f.width) * f.height > 4096 * 4096) return false;  // (a damaged file can say 65535 x 65535)
    Bytes dds;
    if (!pictureAsFile("frame.dds", f.dds, fittedPicture(picture, f.width, f.height, corner), dds)) return false;
    f.dds = std::move(dds);
    return true;
}
bool cornerOf(const std::string& file) { return file == "cursor\\arrow"; }  // (it points with its corner, the others with their middle)
}  // namespace

bool ModInterface::read(const std::string& file, int scale, DdsGrp& out, std::string& error) const {
    const ModFolderFiles files(game_, folder_);
    Bytes b;
    bool mod = false;
    if (files.has(fileName(file, scale))) return files.read(fileName(file, scale), b, mod, error) && out.read(b, error);
    if (!gameFile(file, scale, out, error)) return false;
    for (const int from : kScales) {
        if (from == scale || !files.has(fileName(file, from))) continue;
        DdsGrp other, game;
        if (!files.read(fileName(file, from), b, mod, error) || !other.read(b, error) || !gameFile(file, from, game, error)) return false;
        // As many frames as the mod's. One that the game does not have is like the game's last, and as large as the mod's in this size.
        for (size_t k = out.frames.size(); k < other.frames.size() && !out.frames.empty(); ++k) {
            const auto size = [&](int v) { return uint16_t(std::clamp(v * scale / from, 1, 4096)); };
            out.frames.push_back(out.frames.back());
            out.frames[k].width = size(other.frames[k].width), out.frames[k].height = size(other.frames[k].height);
        }
        if (out.frames.size() > other.frames.size()) out.frames.resize(other.frames.size());
        for (size_t k = 0; k < std::min(out.frames.size(), other.frames.size()); ++k)
            if (!sameFrame(other, game, k))
                if (const ArtPicture p = picture(other, int(k)); !p.empty()) putFrame(out, int(k), p, cornerOf(file));
        break;
    }
    return true;
}

bool ModInterface::changed(const std::string& file, std::set<int>& frames, std::string& error) const {
    frames.clear();
    const ModFolderFiles files(game_, folder_);
    for (const int scale : kScales) {
        Bytes b;
        bool mod = false;
        DdsGrp own, game;
        if (!files.has(fileName(file, scale))) continue;
        if (!files.read(fileName(file, scale), b, mod, error) || !own.read(b, error)) return false;
        if (std::string none; !gameFile(file, scale, game, none)) game = {};
        for (size_t k = 0; k < std::max(own.frames.size(), game.frames.size()); ++k)  // (also the ones that the mod's file does not have)
            if (!sameFrame(own, game, k)) frames.insert(int(k));
    }
    return true;
}

bool ModInterface::finish(const std::string& file, const std::array<DdsGrp, 3>& now, ModFileChanges& out, std::string& error) const {
    ModFileChanges all;
    bool own = false;
    for (int s = 0; s < 3; ++s) {
        DdsGrp game;
        if (std::string none; !gameFile(file, kScales[s], game, none)) game = {};
        bool other = now[size_t(s)].frames.size() != game.frames.size();
        for (size_t k = 0; !other && k < game.frames.size(); ++k) other = !sameFrame(now[size_t(s)], game, k);
        own |= other;
        all.emplace_back(fileName(file, kScales[s]), now[size_t(s)].write());
        if (all.back().second.size() > (32u << 20)) return error = "the file gets too large", false;
    }
    if (!own)  // (all three are the game's: the mod needs none)
        for (auto& c : all) c.second.clear();
    out.insert(out.end(), all.begin(), all.end());
    return true;
}

bool ModInterface::set(const std::string& file, const std::vector<int>& frames, const ArtPicture& picture, ModFileChanges& out, std::string& error) const {
    if (picture.empty()) return error = "the picture is empty", false;
    std::array<DdsGrp, 3> now;
    bool any = false;
    for (int s = 0; s < 3; ++s) {
        DdsGrp& f = now[size_t(s)];
        if (!read(file, kScales[s], f, error)) return false;
        for (int k = 0; k < int(f.frames.size()); ++k) {
            if (!frames.empty() && std::find(frames.begin(), frames.end(), k) == frames.end()) continue;
            if (!putFrame(f, k, picture, cornerOf(file))) return error = "cannot make the picture", false;
            any = true;
        }
    }
    if (!any) return error = "there is no such picture", false;
    return finish(file, now, out, error);
}

bool ModInterface::reset(const std::string& file, const std::vector<int>& frames, ModFileChanges& out, std::string& error) const {
    std::array<DdsGrp, 3> now;
    for (int s = 0; s < 3; ++s) {
        DdsGrp game;
        if (!read(file, kScales[s], now[size_t(s)], error) || !gameFile(file, kScales[s], game, error)) return false;
        if (frames.empty()) {
            now[size_t(s)] = std::move(game);
            continue;
        }
        auto& f = now[size_t(s)].frames;
        for (const int k : std::set<int, std::greater<>>(frames.begin(), frames.end())) {  // (from the last: a frame that goes moves the later ones)
            if (k < 0) continue;
            if (k < int(game.frames.size())) {
                for (size_t add = f.size(); add <= size_t(k); ++add) f.push_back(game.frames[add]);
                f[size_t(k)] = game.frames[size_t(k)];
            } else if (k < int(f.size())) f.erase(f.begin() + k);
        }
    }
    return finish(file, now, out, error);
}

ArtPicture fittedPicture(const ArtPicture& picture, int width, int height, bool corner) {
    if (picture.empty() || width <= 0 || height <= 0) return {};
    if (picture.width == width && picture.height == height) return picture;
    const double k = std::min(double(width) / picture.width, double(height) / picture.height);
    const int w = std::clamp(int(std::lround(picture.width * k)), 1, width), h = std::clamp(int(std::lround(picture.height * k)), 1, height);
    const ArtPicture fitted = resizedPicture(picture, w, h);
    if (w == width && h == height) return fitted;
    ArtPicture out = ArtPicture::blank(width, height);
    const int x0 = corner ? 0 : (width - w) / 2, y0 = corner ? 0 : (height - h) / 2;
    for (int y = 0; y < h; ++y) std::copy_n(fitted.rgba.begin() + std::ptrdiff_t(size_t(y) * size_t(w) * 4), size_t(w) * 4, out.at(x0, y0 + y));
    return out;
}

// --- The colors -----------------------------------------------------------------------------------------------------------------

namespace {
constexpr size_t kPcxHead = 128, kPcxTail = 769;
bool pcxHead(const Bytes& b, int& w, int& h, int& line) {
    if (b.size() < kPcxHead + kPcxTail || b[0] != 10 || b[2] != 1 || b[3] != 8 || b[65] != 1 || b[b.size() - kPcxTail] != 12) return false;
    w = int(u16(b, 8)) - int(u16(b, 4)) + 1, h = int(u16(b, 10)) - int(u16(b, 6)) + 1, line = int(u16(b, 66));
    return w > 0 && h > 0 && line >= w && int64_t(line) * h <= (1 << 20);
}
}  // namespace

bool readPcxNumbers(const Bytes& file, std::vector<uint8_t>& numbers, int& width, int& height) {
    int line = 0;
    if (!pcxHead(file, width, height, line)) return false;
    std::vector<uint8_t> raw;
    const size_t want = size_t(line) * size_t(height), end = file.size() - kPcxTail;
    for (size_t p = kPcxHead; raw.size() < want && p < end;) {
        const uint8_t c = file[p++];
        if ((c & 0xC0) == 0xC0 && p < end) raw.insert(raw.end(), size_t(c & 0x3F), file[p++]);
        else raw.push_back(c);
    }
    if (raw.size() < want) return false;
    numbers.clear();
    for (int y = 0; y < height; ++y) numbers.insert(numbers.end(), raw.begin() + std::ptrdiff_t(y) * line, raw.begin() + std::ptrdiff_t(y) * line + width);
    return true;
}

bool writePcxNumbers(Bytes& file, const std::vector<uint8_t>& numbers) {
    int w = 0, h = 0, line = 0;
    if (!pcxHead(file, w, h, line) || numbers.size() != size_t(w) * size_t(h)) return false;
    Bytes out(file.begin(), file.begin() + std::ptrdiff_t(kPcxHead));
    for (int y = 0; y < h; ++y) {
        std::vector<uint8_t> row(numbers.begin() + std::ptrdiff_t(y) * w, numbers.begin() + std::ptrdiff_t(y + 1) * w);
        row.resize(size_t(line), 0);
        for (size_t x = 0; x < row.size();) {  // (a run ends with its row)
            size_t n = 1;
            while (x + n < row.size() && n < 63 && row[x + n] == row[x]) ++n;
            if (n > 1 || row[x] >= 0xC0) out.push_back(uint8_t(0xC0 | n));
            out.push_back(row[x]);
            x += n;
        }
    }
    out.insert(out.end(), file.end() - std::ptrdiff_t(kPcxTail), file.end());
    file = std::move(out);
    return true;
}

// (The game's eight tilesets: the other numbers are terrain colors, which are not the same in each, or move, as water does.)
const std::vector<uint8_t>& PlayerColors::choices() {
    static const std::vector<uint8_t> all = [] {
        std::vector<uint8_t> v{0};
        for (int i = 14; i < 200; ++i) v.push_back(uint8_t(i));
        v.push_back(255);
        return v;
    }();
    return all;
}

bool PlayerColors::load(const GameData& game, const std::filesystem::path& folder, std::string& error) {
    *this = {};
    const ModFolderFiles files(game, folder);
    bool mod = false;
    int w = 0, h = 0;
    Bytes wpe;
    if (!game.readFileOffThread("tileset\\jungle.wpe", wpe, error)) return false;
    if (wpe.size() < 1024) return error = "the palette of the game is damaged", false;
    for (size_t i = 0; i < 256; ++i) std::copy_n(wpe.begin() + std::ptrdiff_t(4 * i), 3, palette_.begin() + std::ptrdiff_t(3 * i));
    if (!game.readFileOffThread(kUnits, gameUnitFile_, error) || !game.readFileOffThread(kMinimap, gameMinimapFile_, error)) return false;
    if (!readPcxNumbers(gameUnitFile_, gameUnits_, w, h) || !readPcxNumbers(gameMinimapFile_, gameMinimap_, gameMinimapWidth_, h)) return error = "the colors of the game are damaged", false;
    if (!files.read(kUnits, unitFile_, mod, error) || !files.read(kMinimap, minimapFile_, mod, error)) return false;
    if (!readPcxNumbers(unitFile_, units_, w, h)) return units_.clear(), error = std::string(kUnits) + " is damaged", false;
    if (!readPcxNumbers(minimapFile_, minimap_, minimapWidth_, minimapRows_)) return units_.clear(), error = std::string(kMinimap) + " is damaged", false;
    return true;
}

int PlayerColors::unit(int color, int shade) const { return color >= 0 && color < count() && shade >= 0 && shade < kShades ? units_[size_t(color) * kShades + size_t(shade)] : -1; }
int PlayerColors::minimap(int color) const { return color >= 0 && color < minimapWidth_ ? minimap_[size_t(color)] : -1; }
uint32_t PlayerColors::rgb(int number) const {
    if (number < 0 || number > 255) return 0;
    const size_t at = size_t(number) * 3;
    return uint32_t(palette_[at]) << 16 | uint32_t(palette_[at + 1]) << 8 | palette_[at + 2];
}
bool PlayerColors::unitChanged(int color) const {
    if (color < 0 || color >= count()) return false;
    if (color >= gameCount()) return true;
    return !std::equal(units_.begin() + std::ptrdiff_t(color) * kShades, units_.begin() + std::ptrdiff_t(color + 1) * kShades, gameUnits_.begin() + std::ptrdiff_t(color) * kShades);
}
bool PlayerColors::minimapChanged(int color) const {
    if (color < 0 || color >= minimapWidth_) return false;
    if (color >= gameMinimapWidth_) return true;
    for (int r = 0; r < minimapRows_; ++r)
        if (minimap_[size_t(r) * size_t(minimapWidth_) + size_t(color)] != gameMinimap_[size_t(color)]) return true;
    return false;
}

// The shades fall as the game's do on the average, each the nearest of the colors that all tilesets have.
std::array<uint8_t, PlayerColors::kShades> PlayerColors::shades(int number) const {
    static constexpr double kFall[kShades] = {1.0, 0.89, 0.81, 0.70, 0.54, 0.44, 0.35, 0.20};
    std::array<uint8_t, kShades> out{};
    const uint32_t c = rgb(number);
    for (int s = 0; s < kShades; ++s) {
        out[size_t(s)] = uint8_t(number);
        if (!s) continue;
        const double want[3] = {((c >> 16) & 255) * kFall[s], ((c >> 8) & 255) * kFall[s], (c & 255) * kFall[s]};
        double best = 1e18;
        for (const uint8_t k : choices()) {
            const uint32_t o = rgb(k);
            const double r = ((o >> 16) & 255) - want[0], g = ((o >> 8) & 255) - want[1], b = (o & 255) - want[2], d = 2 * r * r + 4 * g * g + 3 * b * b;
            if (d < best) best = d, out[size_t(s)] = k;
        }
    }
    return out;
}

bool PlayerColors::put(bool units, std::vector<uint8_t> numbers, ModFileChanges& out, std::string& error) const {
    Bytes b = units ? unitFile_ : minimapFile_;
    const std::vector<uint8_t>& game = units ? gameUnits_ : gameMinimap_;
    if (!writePcxNumbers(b, numbers)) return error = "cannot make the file", false;
    out.emplace_back(units ? kUnits : kMinimap, numbers == game ? Bytes{} : b);
    return true;
}
bool PlayerColors::setUnit(int color, int number, ModFileChanges& out, std::string& error) const {
    if (color < 0 || color >= count() || number < 0 || number > 255) return error = "there is no such color", false;
    std::vector<uint8_t> n = units_;
    const auto all = shades(number);
    // (the game's own color again: its own shades)
    for (int s = 0; s < kShades; ++s)
        n[size_t(color) * kShades + size_t(s)] = color < gameCount() && gameUnits_[size_t(color) * kShades] == number ? gameUnits_[size_t(color) * kShades + size_t(s)] : all[size_t(s)];
    return put(true, std::move(n), out, error);
}
bool PlayerColors::setMinimap(int color, int number, ModFileChanges& out, std::string& error) const {
    if (color < 0 || color >= minimapWidth_ || number < 0 || number > 255) return error = "there is no such color", false;
    std::vector<uint8_t> n = minimap_;
    for (int r = 0; r < minimapRows_; ++r) n[size_t(r) * size_t(minimapWidth_) + size_t(color)] = uint8_t(number);
    return put(false, std::move(n), out, error);
}
bool PlayerColors::reset(const std::vector<int>& colors, ModFileChanges& out, std::string& error) const {
    std::vector<uint8_t> units = units_, minimap = minimap_;
    for (const int color : colors) {
        if (unitChanged(color) && color < gameCount()) std::copy_n(gameUnits_.begin() + std::ptrdiff_t(color) * kShades, kShades, units.begin() + std::ptrdiff_t(color) * kShades);
        if (minimapChanged(color) && color < gameMinimapWidth_)
            for (int r = 0; r < minimapRows_; ++r) minimap[size_t(r) * size_t(minimapWidth_) + size_t(color)] = gameMinimap_[size_t(color)];
    }
    if (units != units_ && !put(true, std::move(units), out, error)) return false;
    return minimap == minimap_ || put(false, std::move(minimap), out, error);
}

}  // namespace stardraft
