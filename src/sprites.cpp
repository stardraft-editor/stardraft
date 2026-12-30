#include "stardraft/sprites.h"

#include <utility>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <set>

#include "byteio.h"
#include "tbl.h"
#include "stardraft/game_data.h"
#include "stardraft/terrain.h"
#include "stardraft/tileset.h"
#include "stardraft/units.h"

namespace stardraft {

// --- GRP ---------------------------------------------------------------------------------------

bool Grp::parse(std::span<const uint8_t> d) {
    if (d.size() < 6) return false;
    uint16_t count = readU16(d, 0);
    width = readU16(d, 2);
    height = readU16(d, 4);
    if (d.size() < 6 + size_t(count) * 8) return false;
    frames.assign(count, {});
    for (uint16_t f = 0; f < count; ++f) {
        size_t h = 6 + size_t(f) * 8;
        Frame& fr = frames[f];
        fr.x = d[h], fr.y = d[h + 1], fr.width = d[h + 2], fr.height = d[h + 3];
        size_t base = readU32(d, h + 4);
        fr.pixels.assign(size_t(fr.width) * fr.height, 0);
        if (base + size_t(fr.height) * 2 > d.size()) return false;
        // Each row: RLE of skip (0x80|n), repeat (0x40|n, value), or copy (n, n bytes).
        for (int row = 0; row < fr.height; ++row) {
            size_t p = base + readU16(d, base + row * 2);
            int x = 0;
            while (x < fr.width && p < d.size()) {
                uint8_t c = d[p++];
                if (c & 0x80) {
                    x += c & 0x7f;
                } else if (c & 0x40) {
                    if (p >= d.size()) return false;
                    uint8_t v = d[p++];
                    for (int n = c & 0x3f; n > 0 && x < fr.width; --n) fr.pixels[size_t(row) * fr.width + x++] = v;
                } else {
                    for (int n = c; n > 0 && x < fr.width && p < d.size(); --n) fr.pixels[size_t(row) * fr.width + x++] = d[p++];
                }
            }
        }
    }
    return true;
}

// --- Data tables --------------------------------------------------------------------------------

namespace {

constexpr size_t kUnits = 228, kFlingies = 209, kSprites = 517, kImages = 999;
constexpr uint16_t kNoUnit = 228;

// Decode an 8-bit RLE PCX; returns palette indices.
std::vector<uint8_t> decodePcx(const Bytes& pcx, int& w, int& h) {
    std::vector<uint8_t> out;
    if (pcx.size() < 128) return out;
    w = readU16(pcx, 8) - readU16(pcx, 4) + 1;
    h = readU16(pcx, 10) - readU16(pcx, 6) + 1;
    int bytesPerLine = readU16(pcx, 66);
    std::vector<uint8_t> raw;
    size_t p = 128;
    while (raw.size() < size_t(bytesPerLine) * h && p < pcx.size()) {
        uint8_t c = pcx[p++];
        if ((c & 0xC0) == 0xC0 && p < pcx.size()) raw.insert(raw.end(), c & 0x3F, pcx[p++]);
        else raw.push_back(c);
    }
    out.resize(size_t(w) * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            size_t i = size_t(y) * bytesPerLine + x;
            out[size_t(y) * w + x] = i < raw.size() ? raw[i] : 0;
        }
    return out;
}

}  // namespace

namespace {

// Argument layout of each iscript opcode (community-documented opcode table); 0xFF = variable/unknown.
const char* kOpArgs[0x45] = {
    "H",   "H",   "b",   "b",   "bb",  "B",   "BB",  "H",   "Hbb", "Hbb", "H",   "H",   "",    "Hbb", "Hbb", "Hbb",
    "Hbb", "Hbb", "H",   "Hbb", "Hbb", "HB",  "",    "B",   "H",   nullptr, "HH", "",    nullptr, "", "BH",  "B",
    "B",   "",    "B",   "B",   "B",   "B",   "",    "",    "B",   "B",   "",    "B",   "B",   "",    "",    "",
    "",    "B",   "",    "",    "B",   "H",   "",    "H",   "B",   "H",   "HH",  "HHH", "HHH", "bb",  "",    "H",
    "H",   "B",   "Hbb", "",    ""};

size_t argSize(const char* a) {
    size_t n = 0;
    for (; *a; ++a) n += *a == 'H' ? 2 : 1;
    return n;
}

}  // namespace

std::vector<IscriptLine> disassembleIscript(const Bytes& d, size_t start, size_t maxLines) {
    static const char* kNames[0x45] = {
        "playfram", "playframtile", "sethorpos", "setvertpos", "setpos", "wait", "waitrand", "goto", "imgol", "imgul", "imgolorig", "switchul", "__0c",
        "imgoluselo", "imguluselo", "sprol", "highsprol", "lowsprul", "uflunstable", "spruluselo", "sprul", "sproluselo", "end", "setflipstate",
        "playsnd", "playsndrand", "playsndbtwn", "domissiledmg", "attackmelee", "followmaingraphic", "randcondjmp", "turnccwise", "turncwise",
        "turn1cwise", "turnrand", "setspawnframe", "sigorder", "attackwith", "attack", "castspell", "useweapon", "move", "gotorepeatattk",
        "engframe", "engset", "__2d", "nobrkcodestart", "nobrkcodeend", "ignorerest", "attkshiftproj", "tmprmgraphicstart", "tmprmgraphicend",
        "setfldirect", "call", "return", "setflspeed", "creategasoverlays", "pwrupcondjmp", "trgtrangecondjmp", "trgtarccondjmp",
        "curdirectcondjmp", "imgulnextid", "__3e", "liftoffcondjmp", "warpoverlay", "orderdone", "grdsprol", "__43", "dogrddamage"};
    // Which argument is a place in the script (a jump or a call), -1 if none.
    auto labelArg = [](uint8_t op) {
        switch (op) {
        case 0x07: case 0x35: case 0x39: case 0x3F: return 0;
        case 0x1E: case 0x3A: return 1;
        case 0x3B: case 0x3C: return 2;
        default: return -1;
        }
    };
    auto hex = [](unsigned v, int digits) {
        char b[16];
        std::snprintf(b, sizeof b, "%0*X", digits, v);
        return std::string(b);
    };
    std::map<size_t, IscriptLine> code;
    std::set<size_t> labels, seen;
    std::vector<size_t> todo{start};
    while (!todo.empty() && code.size() < maxLines) {
        size_t pc = todo.back();
        todo.pop_back();
        while (pc < d.size() && code.size() < maxLines && seen.insert(pc).second) {
            const uint8_t op = d[pc];
            size_t len = 0;
            std::string args;
            std::vector<IscriptArg> argv;
            if (op == 0x19 || op == 0x1C) {  // a count, then that many sounds
                if (pc + 1 >= d.size()) break;
                len = 1 + 2 * size_t(d[pc + 1]);
                if (pc + 1 + len > d.size()) break;
                argv.push_back({std::to_string(int(d[pc + 1])), "", int(d[pc + 1])});
                for (size_t k = 0; k < d[pc + 1]; ++k) {
                    const int v = readU16(d, pc + 2 + 2 * k);
                    args += (k ? " " : "") + std::to_string(v);
                    argv.push_back({std::to_string(v), "sfxdata", v});
                }
            } else {
                if (op >= 0x45 || !kOpArgs[op]) {
                    code[pc] = {pc, false, "??", hex(op, 2), op, {}, 1};
                    break;
                }
                const char* fmt = kOpArgs[op];
                len = argSize(fmt);
                if (pc + 1 + len > d.size()) break;
                size_t a = pc + 1;
                for (int k = 0; fmt[k]; ++k) {
                    if (!args.empty()) args += ' ';
                    IscriptArg arg;
                    if (fmt[k] == 'H') {
                        const uint16_t v = readU16(d, a);
                        arg.value = v;
                        if (k == labelArg(op)) arg.text = "L_" + hex(v, 4), arg.ref = "label", labels.insert(v), todo.push_back(v);
                        else arg.text = op <= 0x01 ? "0x" + hex(v, 2) : std::to_string(v);
                        if (k == 0) {  // what the first argument points at
                            if (op >= 0x08 && op <= 0x0B) arg.ref = "images";  // imgol, imgul, imgolorig, switchul
                            if (op == 0x0D || op == 0x0E) arg.ref = "images";  // imgoluselo, imguluselo
                            if ((op >= 0x0F && op <= 0x11) || (op >= 0x13 && op <= 0x15) || op == 0x42) arg.ref = "sprites";
                            if (op == 0x18 || op == 0x1A) arg.ref = "sfxdata";  // playsnd, playsndbtwn
                        }
                        if (k == 1 && op == 0x1A) arg.ref = "sfxdata";
                        a += 2;
                    } else if (fmt[k] == 'b') {
                        arg.value = int(int8_t(d[a])), arg.text = std::to_string(arg.value), ++a;
                    } else {
                        arg.value = int(d[a]), arg.text = std::to_string(arg.value), ++a;
                        if (op == 0x28) arg.ref = "weapons";                                       // useweapon
                        if (op == 0x38) arg.ref = "images", arg.value = 430 + arg.value;           // creategasoverlays: a smoke
                    }
                    args += arg.text;
                    argv.push_back(arg);
                }
            }
            code[pc] = {pc, false, kNames[op], args, op, std::move(argv), 1 + len};
            pc += 1 + len;
            if (op == 0x07 || op == 0x16 || op == 0x36 || op == 0x30) break;  // goto, end, return, ignorerest: the code goes no further
        }
    }
    std::vector<IscriptLine> out;
    for (const auto& [at, line] : code) {
        if (labels.count(at) || at == start) out.push_back({at, true, "L_" + hex(unsigned(at), 4), "", 0, {}, 0});
        out.push_back(line);
    }
    return out;
}

void UnitSprites::applyEdits(const Bytes& sprites, const Bytes& images) {
    if (sprites.size() >= kSprites * 2 && spriteImage_.size() >= kSprites)
        for (size_t i = 0; i < kSprites; ++i) spriteImage_[i] = readU16(sprites, 2 * i);
    {  // the selection circle's image and offset (sprites 130 to 516, as load reads them)
        const size_t n = kSprites - 130, circle = kSprites * 2 + n + kSprites * 2, offset = circle + n;
        if (sprites.size() >= offset + n && spriteSelCircle_.size() >= kSprites && spriteSelOffset_.size() >= kSprites) {
            std::copy(sprites.begin() + long(circle), sprites.begin() + long(circle + n), spriteSelCircle_.begin() + 130);
            std::copy(sprites.begin() + long(offset), sprites.begin() + long(offset + n), spriteSelOffset_.begin() + 130);
        }
    }
    if (imageGrp_.size() != kImages) return;  // the edits are classic .dat files
    if (images.size() >= 3996 + kImages) imageTurns_.assign(images.begin() + 3996, images.begin() + 3996 + kImages);
    if (images.size() >= 7992 + kImages) imageDrawFn_.assign(images.begin() + 7992, images.begin() + 7992 + kImages);
    if (images.size() >= 8991 + kImages) imageRemap_.assign(images.begin() + 8991, images.begin() + 8991 + kImages);
    if (data_ && images.size() >= 9990 + kImages * 4) {  // each image's script, by its edited Iscript ID
        std::vector<int> ids(kImages);
        for (size_t i = 0; i < kImages; ++i) ids[i] = int(readU32(images, 9990 + i * 4));
        loadScripts(*data_, ids);
    }
}

void UnitSprites::applyUnitEdits(const Bytes& units, const Bytes& flingy) {
    if (units.size() >= 228 + kUnits * 2 && unitFlingy_.size() == kUnits) {
        unitFlingy_.assign(units.begin(), units.begin() + kUnits);
        for (size_t i = 0; i < kUnits; ++i) unitSubunit_[i] = readU16(units, 228 + 2 * i);
    }
    if (units.size() >= 2244 + kUnits && unitDirection_.size() == kUnits) unitDirection_.assign(units.begin() + 2244, units.begin() + 2244 + kUnits);
    if (flingy.size() >= kFlingies * 2 && flingySprite_.size() >= kFlingies)
        for (size_t i = 0; i < kFlingies; ++i) flingySprite_[i] = readU16(flingy, 2 * i);
    sprites_.clear(), rgbSprites_.clear();  // the pictures of the unit types
}

std::vector<uint16_t> UnitSprites::changedUnitGraphics(const UnitSprites& game, const UnitSprites& edited) {
    auto look = [](const UnitSprites& s, int image) {
        const size_t i = size_t(image);
        return std::array<int, 5>{image, s.scriptId(image), image >= 0 && i < s.imageTurns_.size() ? s.imageTurns_[i] : 0, s.drawFunction(image),
                                  image >= 0 && i < s.imageRemap_.size() ? s.imageRemap_[i] : 0};
    };
    std::set<uint16_t> subunits;
    for (const UnitSprites* s : {&game, &edited})
        for (uint16_t u : s->unitSubunit_)
            if (u != kNoUnit) subunits.insert(u);
    std::vector<uint16_t> out;
    const size_t units = std::min(game.unitFlingy_.size(), edited.unitFlingy_.size());
    for (uint16_t t = 0; t < units; ++t) {
        if (subunits.count(t)) continue;
        // (the facing and the selection circle too: the map shows them from the edited tables, VIEW-72)
        auto extra = [t](const UnitSprites& s) {
            int img = -1, off = 0;
            const bool circle = s.selectionCircle(t, img, off);
            return std::array<int, 3>{t < s.unitDirection_.size() ? s.unitDirection_[t] : -1, circle ? img : -1, circle ? off : 0};
        };
        if (look(game, game.imageFor(t)) != look(edited, edited.imageFor(t)) ||
            look(game, game.subunitImage(t)) != look(edited, edited.subunitImage(t)) || extra(game) != extra(edited))
            out.push_back(t);
    }
    return out;
}

void UnitSprites::setScriptFiles(const std::vector<Bytes>& files) {
    if (gameScripts_.empty() && (iscripts_.size() != 1 || files.empty())) return;
    if (gameScripts_.empty()) gameScripts_ = iscripts_[0];
    iscripts_.resize(std::max(iscripts_.size(), files.size()));
    for (size_t k = 0; k < iscripts_.size(); ++k) iscripts_[k] = k < files.size() ? files[k] : k || !files.empty() ? Bytes() : gameScripts_;
}

void UnitSprites::loadScripts(const GameData& data, const std::vector<int>& scriptIds) {
    const size_t images = imageGrp_.size();
    scripts_.assign(images, {});
    scriptHeader_.assign(images, {});
    imageScriptId_.assign(images, -1);
    facingSet_.clear();  // (found from the scripts: again for the new ones)
    std::string err;
    // The iscript files do not change: read them once.
    // (each file in its place, read or not: a script ID's high bits give its index, Tables::scriptIdFile)
    if (iscripts_.empty())
        for (const std::string& f : iscriptFiles_) {
            Bytes d;
            if (!data.readFile(f, d, err) || d.size() < 2) d.clear();
            iscripts_.push_back(std::move(d));
        }
    if (std::all_of(iscripts_.begin(), iscripts_.end(), [](const Bytes& d) { return d.empty(); }) || scriptIds.size() < images) return;
    // Each file: a table of (iscript id, offset) pairs, terminated by id 0xFFFF.
    scriptEntries_.clear(), firstEntries_.clear();
    for (size_t f = 0; f < iscripts_.size(); ++f) {
        const Bytes& d = iscripts_[f];
        for (size_t p = d.size() >= 2 ? readU16(d, 0) : d.size(); p + 4 <= d.size(); p += 4) {
            uint16_t id = readU16(d, p);
            if (id == 0xFFFF) break;
            const ScriptAt at{uint8_t(f), readU16(d, p + 2)};
            scriptEntries_.emplace(uint32_t(f) << 16 | id, at);
            firstEntries_.emplace(id, at);
        }
    }
    for (size_t img = 0; img < images; ++img) {
        imageScriptId_[img] = scriptIds[img];
        const ScriptAt* at = findScript(imageScriptId_[img]);
        if (!at && scriptIdFile_ && imageScriptId_[img] >= 0) at = scriptThatFits(int(img), uint16_t(imageScriptId_[img]));
        if (!at || size_t(at->header) + 10 > iscripts_[at->file].size()) continue;
        scriptHeader_[img] = *at;
    }
    auto spriteImage = [&](int sprite) { return sprite >= 0 && size_t(sprite) < spriteImage_.size() ? int(spriteImage_[size_t(sprite)]) : -1; };
    for (size_t img = 0; img < images; ++img) {
        if (!scriptHeader_[img].header) continue;
        const Bytes& d = iscripts_[scriptHeader_[img].file];
        ImageScript& sc = scripts_[img];
        // Init, then Built (what a finished building plays), each read straight through waits to the
        // first jump or end: the frame it rests on and every overlay it creates.
        for (int anim : {0, 16}) {
            size_t q = animOffset(int(img), anim);
            if (!q) continue;
            bool waited = anim != 0;  // past Init's first wait: startFrame is set
            bool builtSeen = false, builtWaited = false;  // (Built's first frame, before it waits)
            for (int n = 0; n < 96 && q < d.size(); ++n) {
                uint8_t op = d[q++];
                if (op >= 0x45 || !kOpArgs[op]) break;
                size_t len = argSize(kOpArgs[op]);
                if (q + len > d.size()) break;
                auto s8 = [&](size_t o) { return int(int8_t(d[q + o])); };
                const int arg = len >= 2 ? readU16(d, q) : 0;
                switch (op) {
                case 0x00:  // playfram
                    if (anim == 0) sc.initFrame = arg;
                    if (!waited) sc.startFrame = arg, sc.startFrameTile = false;
                    // (a building whose Init starts half-built and whose Built shows frame 0, as the Refinery: on the map it
                    // is finished. AlmostBuilt, 15: only a building that is made in steps has it)
                    if (anim == 16 && !builtSeen && !builtWaited && !arg && sc.startFrame && animOffset(int(img), 15)) sc.initFrame = 0;
                    if (anim == 16) builtSeen = true;
                    break;
                case 0x01:  // playframtile
                    if (!waited) sc.startFrame = arg, sc.startFrameTile = true;
                    break;
                case 0x17: if (anim == 0 && !waited) sc.startFlipped = d[q] != 0; break;  // setflipstate
                case 0x05: waited = waited || d[q], builtWaited = true; break;               // wait (0 ticks: goes on)
                case 0x06: waited = waited || d[q] || d[q + 1], builtWaited = true; break;  // waitrand
                case 0x08: case 0x0D: sc.over.push_back({arg, s8(2), s8(3)}); break;   // imgol, imgoluselo
                case 0x0A: sc.over.push_back({arg, 0, 0}); break;                      // imgolorig
                case 0x09: case 0x0E: sc.under.push_back({arg, s8(2), s8(3)}); break;  // imgul, imguluselo
                case 0x3D: sc.under.push_back({int(img) + 1, s8(0), s8(1)}); break;    // imgulnextid
                case 0x34: if (anim == 0) sc.direction = d[q] & 31; break;            // setfldirect
                case 0x0F: case 0x10: case 0x15: sc.over.push_back({spriteImage(arg), len >= 4 ? s8(2) : 0, len >= 4 ? s8(3) : 0}); break;
                case 0x11: case 0x13: case 0x14: sc.under.push_back({spriteImage(arg), s8(2), s8(3)}); break;
                }
                q += len;
                if (op == 0x07 || op == 0x16 || op == 0x30 || op == 0x36) {  // goto, end, ignorerest, return
                    waited = true;
                    break;
                }
            }
        }
        std::erase_if(sc.under, [&](const ImageScript::Overlay& o) { return o.image < 0 || o.image >= int(images); });
        std::erase_if(sc.over, [&](const ImageScript::Overlay& o) { return o.image < 0 || o.image >= int(images) || o.image == int(img); });
    }
}

std::vector<uint32_t> UnitSprites::scriptIds() const {
    std::vector<uint32_t> out;
    if (scriptIdFile_)
        for (const auto& [key, at] : scriptEntries_) out.push_back(key);  // (its file in the high bits, as images.dat has it)
    else
        for (const auto& [id, at] : firstEntries_) out.push_back(id);
    return out;
}

const UnitSprites::ScriptAt* UnitSprites::scriptThatFits(int image, uint16_t id) {
    const Grp* g = grp(image);
    const int frames = g ? int(g->frames.size()) : 0;
    if (!frames) return nullptr;
    for (size_t f = 0; f < iscripts_.size(); ++f) {
        auto it = scriptEntries_.find(uint32_t(f) << 16 | id);
        if (it == scriptEntries_.end() || size_t(it->second.header) + 10 > iscripts_[f].size()) continue;
        const size_t init = headerAnimOffset(iscripts_[f], it->second.header, 0);
        bool fits = init != 0;
        for (const IscriptLine& l : disassembleIscript(iscripts_[f], init, 60))
            if ((l.opcode == 0x00 || l.opcode == 0x01) && !l.argv.empty() && l.argv[0].value >= frames) fits = false;
        if (fits) return &it->second;
    }
    return nullptr;
}

const UnitSprites::ScriptAt* UnitSprites::findScript(int scriptId) const {
    if (scriptId < 0) return nullptr;
    if (scriptIdFile_) {
        auto it = scriptEntries_.find(uint32_t(scriptId));
        return it != scriptEntries_.end() ? &it->second : nullptr;
    }
    auto it = firstEntries_.find(uint16_t(scriptId));
    return it != firstEntries_.end() ? &it->second : nullptr;
}

namespace {
const Bytes kNoCode;
}

const Bytes& UnitSprites::iscript() const { return iscripts_.empty() ? kNoCode : iscripts_.front(); }

const Bytes& UnitSprites::scriptCode(int image) const {
    if (image < 0 || size_t(image) >= scriptHeader_.size() || !scriptHeader_[size_t(image)].header) return kNoCode;
    return iscripts_[scriptHeader_[size_t(image)].file];
}

const Bytes& UnitSprites::scriptCodeById(int scriptId) const {
    const ScriptAt* at = findScript(scriptId);
    return at ? iscripts_[at->file] : kNoCode;
}

size_t UnitSprites::animOffset(int image, int anim) const {
    if (image < 0 || size_t(image) >= scriptHeader_.size() || !scriptHeader_[size_t(image)].header) return 0;
    return headerAnimOffset(scriptCode(image), scriptHeader_[size_t(image)].header, anim);
}

size_t UnitSprites::scriptAnimOffset(int scriptId, int anim) const {
    const ScriptAt* at = findScript(scriptId);
    return at ? headerAnimOffset(iscripts_[at->file], at->header, anim) : 0;
}

size_t UnitSprites::headerAnimOffset(const Bytes& iscript_, size_t h, int anim) const {
    // Header: "SCPE", type, 3 bytes, then one u16 offset per animation; the type sets how many.
    if (h + 8 > iscript_.size()) return 0;
    static const std::map<int, int> counts = {{0, 2},   {1, 2},   {2, 4},   {12, 14}, {13, 14}, {14, 16}, {15, 16}, {20, 22},
                                              {21, 22}, {23, 24}, {24, 26}, {26, 28}, {27, 28}, {28, 30}, {29, 30}};
    auto c = counts.find(iscript_[h + 4]);
    if (c == counts.end() || anim < 0 || anim >= c->second || h + 10 + 2 * size_t(anim) > iscript_.size()) return 0;
    return readU16(iscript_, h + 8 + 2 * size_t(anim));
}

ImageAnim::ImageAnim(const UnitSprites& sprites, int image, uint32_t seed, int anim) {
    const size_t start = sprites.animOffset(image, anim);
    if (!start) return;
    code_ = &sprites.scriptCode(image);
    pc_ = start;
    rng_ = seed * 2654435761u + 1;
    stopped_ = false;
    frame_ = sprites.script(image).initFrame;
    tick();  // the first tick runs up to the first wait
}

void ImageAnim::play(const UnitSprites& sprites, int image, int anim) {
    const size_t start = sprites.animOffset(image, anim);
    if (!start || !code_ || code_ != &sprites.scriptCode(image)) return;
    pc_ = start, wait_ = 0, stopped_ = false;
    tick();
}

bool ImageAnim::tick() {
    if (stopped_) return false;
    if (wait_ > 0 && --wait_ > 0) return false;
    const Bytes& d = *code_;
    const int before = frame_;
    auto rand = [&]() {
        rng_ = rng_ * 1103515245u + 12345u;
        return (rng_ >> 16) & 0x7FFF;
    };
    // Up to the next wait; a loop without one stops the script.
    for (int n = 0; n < 256; ++n) {
        if (pc_ >= d.size()) break;
        const uint8_t op = d[pc_];
        size_t len = 0;
        if (op == 0x19 || op == 0x1C) {  // playsndrand, attackmelee: a count, then that many sounds
            if (pc_ + 1 >= d.size()) break;
            len = 1 + 2 * size_t(d[pc_ + 1]);
        } else {
            if (op >= 0x45 || !kOpArgs[op]) break;
            len = argSize(kOpArgs[op]);
        }
        if (pc_ + 1 + len > d.size()) break;
        const size_t a = pc_ + 1;
        pc_ = a + len;
        switch (op) {
        case 0x1B: case 0x25: case 0x26: case 0x27: case 0x28: attacked_ = true; break;  // the attacks
        case 0x18: sounds_.push_back(readU16(d, a)); break;  // playsnd
        case 0x19:                                           // playsndrand
        case 0x1C:                                           // attackmelee
            if (op == 0x1C) attacked_ = true;
            if (d[a]) sounds_.push_back(readU16(d, a + 1 + 2 * (rand() % d[a])));
            break;
        case 0x1A: {  // playsndbtwn
            const int lo = readU16(d, a), hi = std::max<int>(lo, readU16(d, a + 2));
            sounds_.push_back(lo + int(rand() % uint32_t(hi - lo + 1)));
            break;
        }
        case 0x00:  // playfram
        case 0x01:  // playframtile
            frame_ = readU16(d, a);
            break;
        case 0x05:  // wait
            if (d[a]) {
                wait_ = d[a];
                return frame_ != before;
            }
            break;
        case 0x06: {  // waitrand
            const int lo = d[a], hi = std::max<int>(d[a], d[a + 1]);
            wait_ = lo + int(rand() % uint32_t(hi - lo + 1));
            if (wait_) return frame_ != before;
            break;
        }
        case 0x07: pc_ = readU16(d, a); break;  // goto
        case 0x02: ox_ = int8_t(d[a]); break;   // sethorpos
        case 0x03: oy_ = int8_t(d[a]); break;   // setvertpos
        case 0x04: ox_ = int8_t(d[a]), oy_ = int8_t(d[a + 1]); break;  // setpos
        case 0x1F: turn_ -= d[a]; break;        // turnccwise
        case 0x20: turn_ += d[a]; break;        // turncwise
        case 0x21: ++turn_; break;              // turn1cwise
        case 0x22: turn_ += rand() % 4 == 1 ? -int(d[a]) : int(d[a]); break;  // turnrand (as SpriteSim)
        case 0x34: setDir_ = d[a] & 31, turn_ = 0; break;  // setfldirect
        case 0x32: hidden_ = true; break;                  // tmprmgraphicstart
        case 0x33: hidden_ = false; break;                 // tmprmgraphicend
        case 0x1E:                              // randcondjmp
            if (int(rand() & 255) <= d[a]) pc_ = readU16(d, a + 1);
            break;
        case 0x35: ret_ = pc_, pc_ = readU16(d, a); break;  // call
        case 0x36: pc_ = ret_; break;                       // return
        case 0x16:                                          // end
        case 0x30:                                          // ignorerest
            stopped_ = true;
            return frame_ != before;
        default: break;
        }
    }
    stopped_ = true;
    return frame_ != before;
}

int UnitSprites::facingDirection(uint16_t unitType, int direction) const {
    return unitType < unitDirection_.size() && unitDirection_[unitType] < 32 ? unitDirection_[unitType]
           : direction >= 0                                                  ? direction % 32
                                                                             : 12;
}

int UnitSprites::facingSet(int image) const {
    if (image < 0) return 17;
    if (facingSet_.size() <= size_t(image)) facingSet_.resize(size_t(image) + 1, 0);
    if (!facingSet_[size_t(image)]) {
        // (the frames its animations play: more set starts of 32 than of 17 make it a set of 32; a frame of both, as
        // 544, counts for neither, and a frame of a run (a death's 0x1D0 .. 0x1D8) that is one by chance is outvoted)
        auto vote = [&](int img) {
            int by32 = 0, by17 = 0;
            for (int anim = 0; anim < 30; ++anim)
                if (const size_t at = animOffset(img, anim))
                    for (const IscriptLine& l : disassembleIscript(scriptCode(img), at))
                        if ((l.opcode == 0x00 || l.opcode == 0x01) && !l.argv.empty() && l.argv[0].value) {
                            const int v = l.argv[0].value;
                            if (v % 17 == 0 && v % 32) ++by17;
                            else if (v % 32 == 0 && v % 17) ++by32;
                        }
            return by32 > by17;
        };
        // The set is the graphic's: an image whose script plays its GRP as sets of 17 (an old script: the Maverick's
        // terran\maverick.grp with the Marine's) while another image of that GRP, or of a look of it (the same name up to a
        // "-": maverick-futurist.grp, maverick-upstart.grp, with as many frames), plays it as sets of 32 has sets of 32 too
        // (its frames 17, 34, ... are other facings: it turned round).
        bool is32 = vote(image);
        if (!is32 && size_t(image) < imageGrp_.size() && imageGrp_[size_t(image)])  // (another image of the same GRP)
            for (size_t o = 0; o < imageGrp_.size() && !is32; ++o)
                if (o != size_t(image) && imageGrp_[o] == imageGrp_[size_t(image)]) is32 = vote(int(o));
        auto stem = [&](int img) {
            if (img < 0 || size_t(img) >= imageGrp_.size() || !imageGrp_[size_t(img)] || imageGrp_[size_t(img)] > imagePaths_.size()) return std::string();
            std::string n = imagePaths_[imageGrp_[size_t(img)] - 1];
            n = n.substr(n.find_last_of("\\/") == std::string::npos ? 0 : n.find_last_of("\\/") + 1);
            if (const size_t dot = n.rfind('.'); dot != std::string::npos) n.resize(dot);
            for (char& ch : n) ch = char(std::tolower((unsigned char)ch));
            return n.substr(0, n.find('-'));  // (the looks of a graphic: its name up to a "-")
        };
        const std::string own = is32 ? std::string() : stem(image);
        if (!own.empty())
            for (size_t o = 0; o < imageGrp_.size() && !is32; ++o) {
                if (o == size_t(image) || imageGrp_[o] == 0) continue;
                const std::string other = stem(int(o));
                if (other != own || !vote(int(o))) continue;
                auto& self = const_cast<UnitSprites&>(*this);
                const Grp *a = self.grp(image), *b = self.grp(int(o));
                is32 = a && b && a->frames.size() == b->frames.size();
            }
        // (by its index: loading a GRP above may have made the list again)
        if (facingSet_.size() <= size_t(image)) facingSet_.resize(size_t(image) + 1, 0);
        facingSet_[size_t(image)] = is32 ? 32 : 17;
    }
    return facingSet_[size_t(image)];
}

int UnitSprites::facingIndex(int image, int dir32, bool& flip) const {
    const int d = ((dir32 % 32) + 32) % 32;
    flip = facingSet(image) == 17 && d > 16;
    return flip ? 32 - d : d;
}

const ImageScript& UnitSprites::script(int image) const {
    static const ImageScript none;
    return image >= 0 && size_t(image) < scripts_.size() ? scripts_[image] : none;
}

bool UnitSprites::isShadow(int image) const {
    return image >= 0 && size_t(image) < imageDrawFn_.size() && imageDrawFn_[image] == 10;
}

UnitSprites::UnitSprites() = default;
UnitSprites::~UnitSprites() = default;

bool UnitSprites::load(const GameData& data, std::string& error) {
    if (const UnitDataLoader* l = data.unitDataLoader(); l && l->sprites) return l->sprites(data, *this, error);
    Bytes units, flingy, sprites, images;
    if (!data.readFile("arr\\units.dat", units, error) || !data.readFile("arr\\flingy.dat", flingy, error) ||
        !data.readFile("arr\\sprites.dat", sprites, error) || !data.readFile("arr\\images.dat", images, error))
        return false;
    if (units.size() < 2472 || flingy.size() < kFlingies * 2 || sprites.size() < kSprites * 2 ||
        images.size() < 9990 + kImages * 4) {
        error = "unexpected .dat sizes";
        return false;
    }
    Tables t;
    t.unitFlingy.assign(units.begin(), units.begin() + kUnits);
    t.unitSubunit.resize(kUnits);
    t.unitDirection.assign(units.begin() + 2244, units.begin() + 2244 + kUnits);
    for (size_t i = 0; i < kUnits; ++i) t.unitSubunit[i] = readU16(units, 228 + 2 * i);
    t.flingySprite.resize(kFlingies);
    for (size_t i = 0; i < kFlingies; ++i) t.flingySprite[i] = readU16(flingy, 2 * i);
    t.spriteImage.resize(kSprites);
    for (size_t i = 0; i < kSprites; ++i) t.spriteImage[i] = readU16(sprites, 2 * i);
    // sprites.dat after the images (u16 x 517): health bar u8 x 387, unknown u8 x 517, visible u8 x 517,
    // selection circle image u8 x 387, selection circle vertical offset u8 x 387 (sprites 130-516).
    {
        const size_t n = kSprites - 130, circle = kSprites * 2 + n + kSprites * 2, offset = circle + n;
        t.spriteSelCircle.assign(kSprites, uint8_t(0));
        t.spriteSelOffset.assign(kSprites, uint8_t(0));
        if (sprites.size() >= offset + n) {
            std::copy(sprites.begin() + long(circle), sprites.begin() + long(circle + n), t.spriteSelCircle.begin() + 130);
            std::copy(sprites.begin() + long(offset), sprites.begin() + long(offset + n), t.spriteSelOffset.begin() + 130);
        }
    }
    t.imageGrp.resize(kImages);
    for (size_t i = 0; i < kImages; ++i) t.imageGrp[i] = readU32(images, 4 * i);
    t.imageTurns.assign(images.begin() + 3996, images.begin() + 3996 + kImages);
    t.imageDrawFn.assign(images.begin() + 7992, images.begin() + 7992 + kImages);
    t.imageRemap.assign(images.begin() + 8991, images.begin() + 8991 + kImages);
    t.imageScriptId.resize(kImages);
    for (size_t i = 0; i < kImages; ++i) t.imageScriptId[i] = int(readU32(images, 9990 + i * 4));
    {
        // After the u32 iscript ids (9990): shield, attack, damage, special, landing dust, lift-off overlays.
        // All six lo files: attack, damage, special, landing dust, lift-off (in images.dat order after the shield's), shield.
        const size_t at[6] = {17982, 21978, 25974, 29970, 33966, 13986};
        for (int k = 0; k < 6; ++k) {
            t.imageOverlays[k].assign(kImages, 0);
            if (images.size() >= at[k] + kImages * 4)
                for (size_t i = 0; i < kImages; ++i) t.imageOverlays[k][i] = readU32(images, at[k] + 4 * i);
        }
    }
    return loadTables(data, std::move(t), error);
}

bool UnitSprites::loadTables(const GameData& data, Tables t, std::string& error) {
    data_ = &data;
    noPicture_ = extraImage(kNoPicture);
    sprites_.clear(), rgbSprites_.clear();  // loaded again: the game's graphics, without edits
    grps_.clear();
    Bytes tbl, tunit;
    if (t.imagePaths.empty()) {
        if (!data.readFile("arr\\images.tbl", tbl, error)) return false;
        TblStrings paths = parseTbl(tbl);
        if (paths.bad) {
            error = tblDamaged("arr\\images.tbl", paths.bad);
            return false;
        }
        t.imagePaths = std::move(paths.strings);
    }
    // Every table of a file as long as the file's first one.
    const size_t units = t.unitFlingy.size(), sprites = t.spriteImage.size(), images = t.imageGrp.size();
    t.unitSubunit.resize(units, kNoUnit), t.unitDirection.resize(units, uint8_t(32));
    t.spriteSelCircle.resize(sprites), t.spriteSelOffset.resize(sprites);
    t.imageTurns.resize(images), t.imageDrawFn.resize(images), t.imageRemap.resize(images), t.imageScriptId.resize(images, -1);
    for (auto& o : t.imageOverlays) o.resize(images);
    unitFlingy_ = std::move(t.unitFlingy);
    unitSubunit_ = std::move(t.unitSubunit);
    unitDirection_ = std::move(t.unitDirection);
    flingySprite_ = std::move(t.flingySprite);
    spriteImage_ = std::move(t.spriteImage);
    spriteSelCircle_ = std::move(t.spriteSelCircle);
    spriteSelOffset_ = std::move(t.spriteSelOffset);
    imageGrp_ = std::move(t.imageGrp);
    imageTurns_ = std::move(t.imageTurns);
    imageDrawFn_ = std::move(t.imageDrawFn);
    imageRemap_ = std::move(t.imageRemap);
    for (int k = 0; k < 6; ++k) imageOverlays_[k] = std::move(t.imageOverlays[k]);
    imageSpecial_ = imageOverlays_[2];
    imagePaths_ = std::move(t.imagePaths);
    iscriptFiles_ = std::move(t.iscriptFiles);
    scriptIdFile_ = t.scriptIdFile;
    iscripts_.assign(std::make_move_iterator(t.iscripts.begin()), std::make_move_iterator(t.iscripts.end()));
    gameScripts_.clear();
    loadScripts(data, t.imageScriptId);

    // Player colors: tunit.pcx holds 8 palette indices per color row, side by side (a mod's: 256 rows); tminimap.pcx a
    // palette index per row, a line of them per tileset.
    if (data.readFile("game\\tunit.pcx", tunit, error)) {
        int w = 0, h = 0;
        std::vector<uint8_t> px = decodePcx(tunit, w, h);
        playerColors_.assign(px.begin(), px.begin() + std::min<size_t>(px.size(), size_t(w)));
    }
    if (Bytes select; data.readFile("game\\tselect.pcx", select, error)) {
        int w = 0, h = 0;
        selectionColors_ = decodePcx(select, w, h);
    }
    if (Bytes mini; data.readFile("game\\tminimap.pcx", mini, error)) {
        int w = 0, h = 0;
        minimapColors_ = decodePcx(mini, w, h), minimapWidth_ = w;
    }
    error.clear();
    return true;
}

bool UnitSprites::setUnitSprites(std::map<uint16_t, uint16_t> sprites, const std::set<int>& keep) {
    std::erase_if(sprites, [&](const auto& s) { return s.first >= unitFlingy_.size() || keep.count(unitFlingy_[s.first]) || imageForSprite(s.second) < 0; });
    if (sprites == unitSprite_) return false;
    unitSprite_ = std::move(sprites);
    sprites_.clear(), rgbSprites_.clear();
    return true;
}

int UnitSprites::imageFor(uint16_t unitType) const {
    const auto own = unitSprite_.find(unitType);
    const int image = own != unitSprite_.end() ? imageForSprite(own->second) : tableImage(unitType);
    return image >= 0 && !imageGrp_[size_t(image)] ? noPicture_ : image;
}

int UnitSprites::tableImage(uint16_t unitType) const {
    if (unitType >= unitFlingy_.size()) return -1;
    uint16_t f = unitFlingy_[unitType];
    if (f >= flingySprite_.size()) return -1;
    uint16_t s = flingySprite_[f];
    if (s >= spriteImage_.size()) return -1;
    uint16_t img = spriteImage_[s];
    return img < imageGrp_.size() ? img : -1;
}

int UnitSprites::imageForSprite(uint16_t sprite) const {
    if (sprite >= spriteImage_.size()) return -1;
    uint16_t img = spriteImage_[sprite];
    return img < imageGrp_.size() ? img : -1;
}

bool UnitSprites::selectionCircle(uint16_t unitType, int& image, int& offsetY) const {
    if (unitType >= unitFlingy_.size()) return false;
    uint16_t f = unitFlingy_[unitType];
    if (f >= flingySprite_.size()) return false;
    uint16_t s = flingySprite_[f];
    if (s < 130 || s >= spriteSelCircle_.size()) return false;
    // Selection circle images are images.dat 561 onwards (22 to 146 pixels), indexed by this field.
    image = 561 + spriteSelCircle_[s];
    offsetY = spriteSelOffset_[s];
    return image < int(imageGrp_.size());
}

int UnitSprites::subunitImage(uint16_t unitType) const {
    if (unitType >= unitSubunit_.size() || unitSubunit_[unitType] == kNoUnit) return -1;
    return tableImage(unitSubunit_[unitType]);
}

int UnitSprites::mapSpriteImage(uint16_t id, bool asUnit, int era, int& frame, bool& flip) const {
    const int image = asUnit ? imageFor(id) : imageForSprite(id);
    frame = 0, flip = false;
    if (image < 0) return image;
    if (asUnit) frame = defaultFrame(id, image, flip);
    else if (size_t(image) < scripts_.size()) frame = scripts_[image].startFrameOn(era), flip = scripts_[image].startFlipped;
    return image;
}

int UnitSprites::defaultFrame(uint16_t unitType, int image, bool& flip, int direction) const {
    flip = false;
    if (image < 0 || size_t(image) >= imageTurns_.size()) return 0;
    // An image that does not turn: the frame its Init rests on (a sieged tank's base: deployed), mirrored if Init does.
    if (!imageTurns_[image]) {
        if (size_t(image) >= scripts_.size()) return 0;
        flip = scripts_[image].startFlipped;
        return scripts_[image].initFrame;
    }
    // Face down-right (direction 12 of 32), or `direction` when units.dat gives a random one, unless units.dat fixes a
    // direction; start from the facing set the image's
    // Init animation shows (facingSet: 17 frames, the left side mirrored, or 32).
    const int dir = facingDirection(unitType, direction);
    const int set = facingSet(image);
    const int base = size_t(image) < scripts_.size() ? scripts_[image].initFrame / set * set : 0;
    return base + facingIndex(image, dir, flip);
}

uint8_t UnitSprites::remap(uint8_t idx, uint8_t owner) const { return remapRow(idx, colorRow_[std::min<size_t>(owner, 11)]); }

uint8_t UnitSprites::remapRow(uint8_t idx, int row) const {
    if (idx >= 8 && idx < 16 && row >= 0 && size_t(row) * 8 + 7 < playerColors_.size()) return playerColors_[size_t(row) * 8 + (idx - 8)];
    return idx;
}

int UnitSprites::minimapColor(int row, int era) const {
    const size_t at = size_t(era) * size_t(minimapWidth_) + size_t(row);
    return row >= 0 && row < minimapWidth_ && at < minimapColors_.size() ? minimapColors_[at] : -1;
}

int UnitSprites::extraImage(const std::string& path) {
    for (size_t i = 0; i < extraPaths_.size(); ++i)
        if (extraPaths_[i] == path) return kExtraImages + int(i);
    extraPaths_.push_back(path);
    return kExtraImages + int(extraPaths_.size() - 1);
}

const std::string* UnitSprites::extraPath(int image) const {
    if (image < kExtraImages || size_t(image - kExtraImages) >= extraPaths_.size()) return nullptr;
    return &extraPaths_[size_t(image - kExtraImages)];
}

namespace {
// kNoPicture's GRP: one frame, a box of 32 x 32 pixels with a question mark. The colors: 8 to 15 are the player's, from
// light to dark, and 255 is white in the palette of each tileset.
std::unique_ptr<Grp> noPictureGrp() {
    constexpr int kSide = 32;
    static constexpr const char* kMark[9] = {".XXXX.", "XX..XX", "....XX", "...XX.", "..XX..", "..XX..", "......", "..XX..", "..XX.."};
    auto g = std::make_unique<Grp>();
    g->width = g->height = kSide;
    Grp::Frame f;
    f.width = f.height = kSide;
    f.pixels.assign(size_t(kSide) * kSide, uint8_t(14));
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x) {
            const int edge = std::min({x, y, kSide - 1 - x, kSide - 1 - y});
            const int mx = (x - 10) / 2, my = (y - 7) / 2;  // (the mark at twice its size)
            const bool mark = x >= 10 && y >= 7 && mx < 6 && my < 9 && kMark[my][mx] == 'X';
            if (edge < 2 || mark) f.pixels[size_t(y) * kSide + x] = mark ? 255 : 9;
        }
    g->frames.push_back(std::move(f));
    return g;
}
}  // namespace

const Grp* UnitSprites::grp(int image) {
    const std::string* extra = extraPath(image);
    if (!extra && (image < 0 || size_t(image) >= imageGrp_.size())) return nullptr;
    auto it = grps_.find(image);
    if (it != grps_.end()) return it->second.get();
    std::unique_ptr<Grp> g;
    if (extra && *extra == kNoPicture) return (grps_[image] = noPictureGrp()).get();
    if (extra) {
        Bytes raw;
        std::string err;
        g = std::make_unique<Grp>();
        if (!data_ || !data_->readFile(*extra, raw, err) || !g->parse(raw)) g.reset();
        return (grps_[image] = std::move(g)).get();
    }
    uint32_t idx = imageGrp_[image];
    if (idx && idx - 1 < imagePaths_.size()) {
        Bytes raw;
        std::string err;
        g = std::make_unique<Grp>();
        if (!data_->readFile("unit\\" + imagePaths_[idx - 1], raw, err) || !g->parse(raw)) g.reset();
    }
    return (grps_[image] = std::move(g)).get();
}

// --- SpriteSim: a sprite run as OpenBW's iscript_execute runs it --------------------------------------------------

SpriteSim::SpriteSim(UnitSprites& sprites, int image, int anim, int dir32, uint32_t seed, int tilesetIndex, double x, double y)
    : sp_(&sprites), heading_((dir32 & 31) * 8), tileset_(tilesetIndex), px_(x), py_(y), rng_(seed * 2654435761u + 1) {
    if (image < 0 || !sprites.initOffset(image)) return;
    main_ = addImage(image, 0, 0, true, -1, false);
    if (anim != 0) playAnim(anim);  // its overlays too (a shadow's Death ends it)
}

int SpriteSim::rand() {
    rng_ = rng_ * 22695477u + 1;
    return int((rng_ >> 16) & 0x7FFF);
}

void SpriteSim::setImageDirection(Image& im, int dir32) {
    if (!im.directional) return;
    // (17 frames, the left side mirrored, or 32: a mod's graphics, as Cosmonarchy's)
    im.dirIndex = sp_->facingIndex(im.id, dir32, im.flipped);
}

void SpriteSim::setDirection(int dir32) { setHeading(dir32 * 8); }

// set_unit_heading: every image faces the new heading ((heading + 4) / 8 of 32 directions).
void SpriteSim::setHeading(int dir256) {
    heading_ = dir256 & 255;
    for (auto& im : images_) setImageDirection(im, direction());
}

void SpriteSim::setTarget(int dir256, int distance) {
    target_ = dir256 < 0 ? -1 : dir256 & 255;
    targetDistance_ = distance;
    if (target_ >= 0 && turnRate_ <= 0) setHeading(target_);
}

// replace_sprite_images: every image goes, and the sprite's image comes again (it runs its Init).
void SpriteSim::replaceImages() {
    if (!running()) return;
    const int id = images_[size_t(main_)].id;
    images_.clear(), children_.clear();
    main_ = 0;
    main_ = addImage(id, 0, 0, true, -1, false);
}

void SpriteSim::warpIn() {
    if (!running()) return;
    replaceImages();
    const size_t start = sp_->scriptAnimOffset(193, 0);
    if (!running() || !start) return;
    Image& im = images_[size_t(main_)];
    im.pc = start, im.wait = 0, im.code = &sp_->scriptCodeById(193);
    execute(main_);
    setModifier(images_[size_t(main_)], 12);
    warp_ = 1, handoff_ = 0;  // the order has the sprite now
}

bool SpriteSim::running() const { return main_ >= 0 && main_ < int(images_.size()) && images_[size_t(main_)].alive; }

int SpriteSim::mainFrame() const { return running() ? images_[size_t(main_)].base + images_[size_t(main_)].dirIndex : 0; }

// A new image above or below `rel` (the main image when -1); it runs its Init at once, as create_image does.
void SpriteSim::setModifier(Image& im, int mod) {
    im.mod = mod;
    if (mod == 17) im.mod1 = 48, im.mod2 = 2;  // warp flash
}

int SpriteSim::addImage(int id, int ox, int oy, bool above, int rel, bool special) {
    if (id < 0 || id >= sp_->imageCount() || images_.size() > 64) return -1;
    Image im;
    im.id = id, im.ox = ox, im.oy = oy, im.special = special, im.directional = sp_->turns(id);
    if (rel < 0) rel = main_;
    setModifier(im, sp_->drawFunction(id));
    // An image made by a cloaking or cloaked image cloaks as it does.
    if (!im.mod && rel >= 0 && rel < int(images_.size()) && images_[size_t(rel)].mod >= 2 && images_[size_t(rel)].mod <= 7) {
        const Image& r = images_[size_t(rel)];
        im.mod = r.mod, im.mod1 = r.mod1, im.mod2 = r.mod2;
    }
    int at = 0;
    if (!images_.empty() && rel >= 0 && rel < int(images_.size())) at = above ? rel : rel + 1;
    // The new image faces as the image that made it.
    if (im.directional && rel >= 0 && rel < int(images_.size())) {
        const Image& r = images_[size_t(rel)];
        const int index = r.flipped ? 32 - r.dirIndex : r.dirIndex;
        setImageDirection(im, index);
    } else setImageDirection(im, direction());
    images_.insert(images_.begin() + at, im);
    if (main_ >= at && images_.size() > 1) ++main_;
    if (images_.size() == 1) main_ = 0;
    if (special) {  // the main image's special point
        auto [x, y] = sp_->loOffset(images_[size_t(main_)].id, 2, mainFrame(), 0);
        images_[size_t(at)].ox = images_[size_t(main_)].flipped ? -x : x, images_[size_t(at)].oy = y;
    }
    runAnim(at, 0);
    return at;
}

void SpriteSim::addChild(int spriteId, int x, int y, bool above, const Image& parent) {
    if (children_.size() > 32) return;
    const int image = sp_->spriteImage(spriteId);
    if (image < 0) return;
    Child c;
    const int index = parent.flipped ? 32 - parent.dirIndex : parent.dirIndex;
    c.sim = std::make_shared<SpriteSim>(*sp_, image, 0, index, rng_ + uint32_t(children_.size()), tileset_);
    c.x = parent.ox + x + int(std::lround(px_)), c.y = parent.oy + y + int(std::lround(py_)), c.above = above;
    children_.push_back(std::move(c));
}

void SpriteSim::runAnim(int index, int anim) {
    Image& im = images_[size_t(index)];
    const size_t start = sp_->animOffset(im.id, anim);
    if (!start) return;
    im.pc = start, im.wait = 0, im.code = &sp_->scriptCode(im.id);
    execute(index);
}

// Only the images there now: an image that the animation makes (imgol) runs its own Init, not this animation. (An
// overlay made above an image moves that image one place down: by index it ran again, and each run made one more
// overlay, up to the limit of images.)
void SpriteSim::playAnim(int anim) {
    for (auto& im : images_) im.queued = im.alive && sp_->animOffset(im.id, anim);
    for (;;) {
        const auto it = std::find_if(images_.begin(), images_.end(), [](const Image& im) { return im.queued; });
        if (it == images_.end()) break;
        it->queued = false;
        runAnim(int(it - images_.begin()), anim);
    }
}

void SpriteSim::tick() {
    if (!sp_) return;
    // While the main image waits, what it ran last stays: the listing keeps its place.
    std::vector<size_t> before = std::move(executed_);
    executed_.clear();
    // order_IncompleteWarping runs before the scripts: at the last tick's signal, the images again with the Warp in
    // animation; at the next one (the flash ended), done.
    if (warp_ && (signals_ & 1)) {
        signals_ &= ~1;
        if (warp_ == 1) replaceImages(), playAnim(21), warp_ = 2;
        else if (warp_ == 2) warp_ = 3;
    }
    // update_unit_heading: toward the target by the turn rate at most.
    if (target_ >= 0 && heading_ != target_) {
        int turn = int(int8_t(uint8_t(target_ - heading_)));
        if (turnRate_ > 0) turn = std::clamp(turn, -turnRate_, turnRate_);
        setHeading(heading_ + turn);
    }
    // Each image, front to back (an image added while this runs ran its Init already).
    for (size_t k = 0; k < images_.size(); ++k) {
        const int before = int(images_.size());
        // The draw function's own clock (OpenBW iscript_execute_sprite): cloaking takes 8 steps of 4 ticks,
        // decloaking the same back; the warp flash brightens to 63 in steps of 3 ticks, then plays Death.
        if (Image& im = images_[k]; im.alive) {
            if (im.mod == 2 || im.mod == 5) {
                if (im.mod2) --im.mod2;
                else if (im.mod2 = 3; ++im.mod1 >= 8) setModifier(im, im.mod + 1);
            } else if (im.mod == 4 || im.mod == 7) {
                if (im.mod2) --im.mod2;
                else if (im.mod2 = 3; im.mod1) --im.mod1;
                else setModifier(im, 0);
            } else if (im.mod == 17) {
                if (im.mod2) --im.mod2;
                else if (im.mod2 = 2; im.mod1 < 63) ++im.mod1;
                else runAnim(int(k), 1), signals_ |= 1;  // image_update_warpin: Death, and the order's signal
            }
        }
        if (images_[k].alive) execute(int(k));
        if (int(images_.size()) > before) k += size_t(int(images_.size()) - before);  // skip what was just added
    }
    for (auto& c : children_)
        if (c.sim) c.sim->tick();
    children_.erase(std::remove_if(children_.begin(), children_.end(), [](const Child& c) { return !c.sim || !c.sim->running(); }), children_.end());
    // Images that ended are gone (OpenBW destroys them); room for the ones scripts make later.
    for (size_t k = images_.size(); k-- > 0;)
        if (!images_[k].alive && int(k) != main_) {
            images_.erase(images_.begin() + long(k));
            if (main_ > int(k)) --main_;
        }
    ran_ = !executed_.empty();
    if (!ran_) executed_ = std::move(before);
}

bool SpriteSim::execute(int index) {
    Image* im = &images_[size_t(index)];
    if (!im->alive) return false;
    if (im->wait) {
        --im->wait;
        return true;
    }
    if (!im->code) return false;
    const Bytes& d = *im->code;
    const bool isMain = index == main_;
    auto u16 = [&](size_t a) { return int(d[a] | d[a + 1] << 8); };
    auto attack = [&](int op, int arg) {
        attacked_ = true;
        if (attacks_.size() < 64) attacks_.push_back({op, arg});  // (nobody takes them: a script's attacks do not pile up)
    };
    for (int n = 0; n < 512; ++n) {
        im = &images_[size_t(index)];
        if (im->pc >= d.size()) break;
        const size_t at = im->pc;
        const uint8_t op = d[at];
        size_t len = 0;
        if (op == 0x19 || op == 0x1C) {
            if (at + 1 >= d.size()) break;
            len = 1 + 2 * size_t(d[at + 1]);
        } else {
            if (op >= 0x45 || !kOpArgs[op]) break;
            len = argSize(kOpArgs[op]);
        }
        if (at + 1 + len > d.size()) break;
        const size_t a = at + 1;
        im->pc = a + len;
        if (isMain) executed_.push_back(at);
        const int8_t sb = int8_t(d[a]);
        switch (op) {
        case 0x00: im->base = u16(a); break;                                                  // playfram
        case 0x01: im->base = u16(a) + tileset_; break;                                       // playframtile
        case 0x02: im->ox = sb; break;                                                        // sethorpos
        case 0x03: im->oy = sb; break;                                                        // setvertpos
        case 0x04: im->ox = sb, im->oy = int8_t(d[a + 1]); break;                             // setpos
        case 0x05:                                                                            // wait
            im->wait = d[a] ? d[a] - 1 : 0;
            if (isMain && d[a] >= 60) handoff_ = 3;  // an idle loop: the order decides what comes next
            return true;
        case 0x06: {                                                                          // waitrand
            const int lo = d[a], hi = std::max<int>(d[a], d[a + 1]);
            im->wait = lo + (rand() & 0xFF) % (hi - lo + 1) - 1;
            if (im->wait < 0) im->wait = 0;
            return true;
        }
        case 0x07: im->pc = size_t(u16(a)); break;                                            // goto
        case 0x08: case 0x09: {                                                               // imgol, imgul
            const int ox = im->ox + int8_t(d[a + 2]), oy = im->oy + int8_t(d[a + 3]);
            if (const int pos = addImage(u16(a), ox, oy, op == 0x08, index, false); pos >= 0 && pos <= index) ++index;
            break;
        }
        case 0x0A: case 0x0B:
            if (const int pos = addImage(u16(a), 0, 0, op == 0x0A, index, true); pos >= 0 && pos <= index) ++index;
            break;         // imgolorig, switchul
        case 0x0D: case 0x0E: {                                                               // imgoluselo, imguluselo
            auto [x, y] = sp_->loOffset(im->id, d[a + 2], im->base + im->dirIndex, d[a + 3]);
            if (const int pos = addImage(u16(a), im->flipped ? -x : x, y, op == 0x0D, index, false); pos >= 0 && pos <= index) ++index;
            break;
        }
        case 0x0F: case 0x10: case 0x42: addChild(u16(a), int8_t(d[a + 2]), int8_t(d[a + 3]), true, *im); break;   // sprol, highsprol, grdsprol
        case 0x11: case 0x14: addChild(u16(a), int8_t(d[a + 2]), int8_t(d[a + 3]), false, *im); break;             // lowsprul, sprul
        case 0x13: addChild(u16(a), int8_t(d[a + 2]), int8_t(d[a + 3]), false, *im); break;                        // spruluselo
        case 0x15: {                                                                          // sproluselo
            auto [x, y] = sp_->loOffset(im->id, d[a + 2], im->base + im->dirIndex, 0);
            addChild(u16(a), im->flipped ? -x : x, y, true, *im);
            break;
        }
        case 0x3D:
            if (const int pos = addImage(im->id + 1, int8_t(d[a]), int8_t(d[a + 1]), false, index, false); pos >= 0 && pos <= index) ++index;
            break;              // imgulnextid
        case 0x16:                                                                            // end
            images_[size_t(index)].alive = false;
            return false;
        case 0x17: im->flipped = d[a] != 0; break;                                            // setflipstate
        case 0x18: sounds_.push_back(u16(a)); break;                                          // playsnd
        case 0x19:                                                                            // playsndrand
            if (d[a]) sounds_.push_back(u16(a + 1 + 2 * size_t(rand() % d[a])));
            break;
        case 0x1A: {                                                                          // playsndbtwn
            const int lo = u16(a), hi = std::max(lo, u16(a + 2));
            sounds_.push_back(lo + rand() % (hi - lo + 1));
            break;
        }
        case 0x1C:                                                                            // attackmelee
            attack(op, 0);
            if (d[a]) sounds_.push_back(u16(a + 1 + 2 * size_t(rand() % d[a])));
            break;
        case 0x25: case 0x28: case 0x31: attack(op, d[a]); break;                             // attackwith, useweapon, attkshiftproj
        case 0x1B: case 0x26: case 0x27: case 0x44: attack(op, 0); break;                     // domissiledmg, attack, castspell, dogrddamage
        case 0x1D:                                                                            // followmaingraphic
            if (main_ >= 0 && main_ < int(images_.size())) {
                const Image& m = images_[size_t(main_)];
                im->base = m.base, im->dirIndex = m.dirIndex, im->flipped = m.flipped;
            }
            break;
        case 0x1E: if ((rand() & 0xFF) <= d[a]) im->pc = size_t(u16(a + 1)); break;          // randcondjmp
        case 0x1F: setHeading(heading_ - 8 * d[a]); break;                                    // turnccwise
        case 0x20: setHeading(heading_ + 8 * d[a]); break;                                    // turncwise
        case 0x21: if (target_ < 0) setHeading(heading_ + 8); break;                          // turn1cwise: not with a target
        case 0x22: setHeading(rand() % 4 == 1 ? heading_ - 8 * d[a] : heading_ + 8 * d[a]); break;  // turnrand
        case 0x34: setHeading(8 * d[a]); break;                                               // setfldirect
        case 0x29: {                                                                          // move: that many pixels ahead
            const double r = heading_ * 3.14159265358979 / 128;
            px_ += d[a] * std::sin(r), py_ -= d[a] * std::cos(r);
            break;
        }
        case 0x24: signals_ |= d[a]; break;                                                   // sigorder
        case 0x40: im->mod1 = d[a], im->mod2 = d[a + 1]; break;                               // warpoverlay: the warp texture's frame
        case 0x3A:                                                                            // trgtrangecondjmp
            if (target_ >= 0 && targetDistance_ <= u16(a)) im->pc = size_t(u16(a + 2));
            break;
        case 0x3B:                                                                            // trgtarccondjmp
            if (target_ >= 0 && std::abs(int(int8_t(uint8_t(u16(a) - target_)))) < u16(a + 2)) im->pc = size_t(u16(a + 4));
            break;
        case 0x2B:                                                                            // engframe
            if (main_ >= 0) im->base = d[a], im->dirIndex = images_[size_t(main_)].dirIndex, im->flipped = images_[size_t(main_)].flipped;
            break;
        case 0x2C:                                                                            // engset
            if (main_ >= 0) {
                const Image& m = images_[size_t(main_)];
                const Grp* g = sp_->grp(m.id);
                im->base = m.base + int(g ? g->frames.size() & 0x7FFF : 0) * d[a], im->dirIndex = m.dirIndex, im->flipped = m.flipped;
            }
            break;
        case 0x32: im->hidden = true; break;                                                  // tmprmgraphicstart
        case 0x33: im->hidden = false; break;                                                 // tmprmgraphicend
        case 0x35: im->ret = im->pc, im->pc = size_t(u16(a)); break;                          // call
        case 0x36: im->pc = im->ret; break;                                                   // return
        case 0x39: if (index != main_) im->pc = size_t(u16(a)); break;                        // pwrupcondjmp
        case 0x3C: {  // curdirectcondjmp: the heading (in 256ths) less than `range` from `dir`
            const int dir = u16(a), range = u16(a + 2);
            const int diff = std::abs(int(int8_t(uint8_t(heading_ - dir))));
            if (diff < range) im->pc = size_t(u16(a + 4));
            break;
        }
        case 0x38: {  // creategasoverlays: a smoke (images 430 and up) at the image's special overlay point
            auto [x, y] = sp_->loOffset(im->id, 2, im->base + im->dirIndex, d[a]);
            if (const int pos = addImage(430 + d[a], im->flipped ? -x : x, y, true, index, false); pos >= 0 && pos <= index) ++index;
            break;
        }
        case 0x30:                                                                            // ignorerest: waits for its order
            im->wait = 10, im->pc = at;
            if (isMain) handoff_ = 2;
            return true;
        case 0x2A: if (isMain) handoff_ = 1, repeats_ = true; break;                           // gotorepeatattk
        default: break;  // orders, movement, targets: nothing to run here (no target, so no condition jumps)
        }
    }
    return true;
}

std::vector<SpriteSim::Draw> SpriteSim::draws(bool images) const {
    std::vector<Draw> out;
    for (const auto& c : children_)  // below: the sprites made under this one
        if (!c.above && c.sim)
            for (auto dd : c.sim->draws()) dd.x += c.x, dd.y += c.y, out.push_back(dd);
    for (size_t k = images ? images_.size() : 0; k-- > 0;) {  // back to front
        const Image& im = images_[k];
        if (!im.alive || im.hidden) continue;
        out.push_back({im.id, im.base + im.dirIndex, im.flipped, im.ox + int(std::lround(px_)), im.oy + int(std::lround(py_)), im.mod, im.mod1});
    }
    for (const auto& c : children_)
        if (c.above && c.sim)
            for (auto dd : c.sim->draws()) dd.x += c.x, dd.y += c.y, out.push_back(dd);
    return out;
}

bool UnitSprites::readOverlay(uint32_t tbl, Bytes& out) const {
    if (overlayFiles_) return overlayFiles_(tbl, out);
    std::string err;
    return tbl && tbl <= imagePaths_.size() && data_->readFile("unit\\" + imagePaths_[tbl - 1], out, err);
}
std::pair<int, int> UnitSprites::loOffset(int image, int lo, int frame, int index) const {
    if (image < 0 || lo < 0 || lo > 5 || size_t(image) >= imageOverlays_[lo].size() || !data_) return {0, 0};
    const uint32_t tbl = imageOverlays_[lo][size_t(image)];
    if (!tbl) return {0, 0};
    auto [it, fresh] = lo_.try_emplace({image, lo});
    if (fresh) {
        // .lol: u32 frames, u32 points per frame, then per frame a u32 file offset to (s8 x, s8 y) pairs.
        Bytes f;
        if (readOverlay(tbl, f) && f.size() >= 8) {
            const uint32_t frames = readU32(f, 0), per = readU32(f, 4);
            for (uint32_t fr = 0; fr < frames && 8 + 4 * size_t(fr) + 4 <= f.size(); ++fr) {
                const size_t o = readU32(f, 8 + 4 * size_t(fr));
                std::vector<std::pair<int8_t, int8_t>> pts;
                for (uint32_t p = 0; p < per && o + 2 * p + 1 < f.size(); ++p) pts.push_back({int8_t(f[o + 2 * p]), int8_t(f[o + 2 * p + 1])});
                it->second.push_back(std::move(pts));
            }
        }
    }
    const auto& v = it->second;
    if (v.empty()) return {0, 0};
    const auto& pts = v[size_t(frame) < v.size() ? size_t(frame) : size_t(frame) % v.size()];
    if (size_t(index) >= pts.size()) return {0, 0};
    return {pts[size_t(index)].first, pts[size_t(index)].second};
}

std::pair<int, int> UnitSprites::specialOffset(int image, int frame) const {
    if (image < 0 || size_t(image) >= imageSpecial_.size() || !imageSpecial_[size_t(image)] || !data_) return {0, 0};
    auto [it, fresh] = specialLo_.try_emplace(image);
    if (fresh) {
        // .lol: u32 frames, u32 offsets per frame, then per frame a u32 file offset to (s8 x, s8 y) pairs.
        const uint32_t tbl = imageSpecial_[size_t(image)];
        Bytes lo;
        if (readOverlay(tbl, lo) && lo.size() >= 8) {
            const uint32_t frames = readU32(lo, 0), per = readU32(lo, 4);
            for (uint32_t f = 0; per && f < frames && 8 + 4 * size_t(f) + 4 <= lo.size(); ++f) {
                const size_t o = readU32(lo, 8 + 4 * size_t(f));
                it->second.push_back(o + 1 < lo.size() ? std::pair{int8_t(lo[o]), int8_t(lo[o + 1])} : std::pair<int8_t, int8_t>{0, 0});
            }
        }
    }
    const auto& v = it->second;
    if (v.empty()) return {0, 0};
    const auto& p = v[size_t(frame) < v.size() ? size_t(frame) : size_t(frame) % v.size()];
    return {p.first, p.second};
}

const std::vector<uint8_t>& UnitSprites::tilesetTable(const Tileset& ts, const std::string& name) const {
    auto [it, fresh] = tilesetTables_.try_emplace({ts.era, name});
    if (fresh && data_) {
        Bytes pcx;
        std::string err;
        int w = 0, h = 0;
        if (data_->readFile(std::string("TileSet\\") + tilesetName(ts.era) + "\\" + name + ".pcx", pcx, err)) it->second = decodePcx(pcx, w, h);
        if (w != 256) it->second.clear();
    }
    return it->second;
}

bool UnitSprites::glowColor(int image, uint8_t index, const Tileset& ts, Rgb& out) const {
    if (drawFunction(image) != 9 || size_t(image) >= imageRemap_.size() || !data_) return false;
    return glowColorOf(imageRemap_[size_t(image)], index, ts, out);
}

bool UnitSprites::glowColorOf(int remap, uint8_t index, const Tileset& ts, Rgb& out) const {
    static const char* names[] = {nullptr, "ofire", "gfire", "bfire", "bexpl"};
    if (remap < 1 || remap > 4 || !data_) return false;
    auto [it, fresh] = remapTables_.try_emplace({ts.era, remap});
    if (fresh) {
        Bytes pcx;
        std::string err;
        int w = 0, h = 0;
        if (data_->readFile(std::string("TileSet\\") + tilesetName(ts.era) + "\\" + names[remap] + ".pcx", pcx, err))
            it->second = decodePcx(pcx, w, h);
    }
    // 256 columns (the color underneath) per row; a glow index n uses row n - 1. Over black: column 0.
    const auto& t = it->second;
    const size_t row = size_t(std::max(1, int(index)) - 1), rows = t.size() / 256;
    if (!rows) return false;
    out = ts.palette[t[std::min(row, rows - 1) * 256]];
    return true;
}

void UnitSprites::drawImage(Sprite& s, int image, int frame, bool flip, uint8_t owner, const Tileset& ts, int dx, int dy, Blend blend) {
    const bool shadow = blend == Blend::Shadow;
    const Grp* g = grp(image);
    if (!g || g->frames.empty()) return;
    const Grp::Frame& f = g->frames[size_t(frame) < g->frames.size() ? frame : 0];
    for (int y = 0; y < f.height; ++y)
        for (int x = 0; x < f.width; ++x) {
            uint8_t idx = f.pixels[size_t(y) * f.width + x];
            if (!idx) continue;
            if (shadow) {
                // Shadows darken what is below: half-transparent black where nothing is drawn yet.
                int bx = flip ? g->width - 1 - (f.x + x) : f.x + x;
                int px = s.originX - g->width / 2 + bx + dx, py = s.originY - g->height / 2 + f.y + y + dy;
                if (px < 0 || py < 0 || px >= s.width || py >= s.height) continue;
                uint8_t* d = &s.rgba[(size_t(py) * s.width + px) * 4];
                if (!d[3]) d[0] = d[1] = d[2] = 0, d[3] = 128;
                continue;
            }
            const uint8_t raw = idx;
            // Palette indices 8-15 are the player color ramp (the owner's color row).
            idx = remap(idx, owner);
            int bx = flip ? g->width - 1 - (f.x + x) : f.x + x;
            int px = s.originX - g->width / 2 + bx + dx, py = s.originY - g->height / 2 + f.y + y + dy;
            if (px < 0 || py < 0 || px >= s.width || py >= s.height) continue;
            if (blend == Blend::Index) {
                uint8_t* d = &s.rgba[(size_t(py) * s.width + px) * 4];
                d[0] = raw, d[1] = idx, d[2] = 0, d[3] = 255;
                continue;
            }
            if (blend == Blend::Glow) {
                // Additive: brightens what is under it.
                Rgb c{};
                if (!glowColor(image, raw, ts, c)) continue;  // (the table's row: no player color)
                uint8_t* d = &s.rgba[(size_t(py) * s.width + px) * 4];
                d[0] = uint8_t(std::min(255, d[0] + c.r)), d[1] = uint8_t(std::min(255, d[1] + c.g)), d[2] = uint8_t(std::min(255, d[2] + c.b));
                d[3] = std::max<uint8_t>(d[3], std::max({c.r, c.g, c.b}));
                continue;
            }
            uint8_t* d = &s.rgba[(size_t(py) * s.width + px) * 4];
            if (teamRgb_ >= 0 && raw >= 8 && raw < 16) {  // (an RGB team color: its ramp, light to dark)
                const int k = 255 - (raw - 8) * 24;
                d[0] = uint8_t((teamRgb_ >> 16 & 255) * k / 255), d[1] = uint8_t((teamRgb_ >> 8 & 255) * k / 255);
                d[2] = uint8_t((teamRgb_ & 255) * k / 255), d[3] = 255;
                continue;
            }
            const Rgb& c = ts.palette[idx];
            d[0] = c.r, d[1] = c.g, d[2] = c.b, d[3] = 255;
        }
}

UnitSprites::IconFiles UnitSprites::readIconFiles(const GameData& data, bool offThread) {
    IconFiles f;
    std::string err;
    const auto read = [&](const char* name, Bytes& out) {
        if (offThread ? data.readFileOffThread(name, out, err) : data.readFile(name, out, err)) return true;
        out.clear();
        return false;
    };
    // (Remastered's paths; then 1.16's, as a mod's data has them)
    if (!read("unit\\cmdicons\\cmdicons.grp", f.icons)) read("unit\\cmdbtns\\cmdicons.grp", f.icons);
    if (!read("game\\ticon.pcx", f.colors)) read("unit\\cmdbtns\\ticon.pcx", f.colors);
    // A mod's icons of its units (the game's DatExtend plugins read this file for units past the game's 228).
    read("unit\\cmdbtns\\uniticons.grp", f.unitIcons);
    return f;
}

void UnitSprites::takeIconFiles(const IconFiles& files) {
    if (std::exchange(iconsTried_, true)) return;
    {
        const Bytes &grp = files.icons, &ticon = files.colors;
        int w = 0, h = 0;
        if (!grp.empty() && ticon.size() > 128 + 769 && ticon[ticon.size() - 769] == 12) {
            std::vector<uint8_t> row = decodePcx(ticon, w, h);
            auto g = std::make_unique<Grp>();
            g->parse(grp);  // the last frames run past the end of the file; the unit icons come first
            if (row.size() >= 17 && g->frames.size() > 227) {
                const uint8_t* pal = ticon.data() + ticon.size() - 768;
                for (int i = 0; i < 17; ++i)
                    for (int c = 0; c < 3; ++c) iconRgb_.push_back(pal[row[std::min<size_t>(i, row.size() - 1)] * 3 + c]);
                if (!files.unitIcons.empty()) {
                    auto u = std::make_unique<Grp>();
                    u->parse(files.unitIcons);
                    if (!u->frames.empty() && u->width && u->height) unitIcons_ = std::move(u);
                }
                const Grp& set = unitIcons_ ? *unitIcons_ : *g;
                const int count = unitIcons_ ? int(std::min<size_t>(unitIcons_->frames.size(), 65535)) : 228;
                // Units without an icon have a placeholder frame ("BLANK", a short line of text; the game has a few of
                // them): a frame less than half as high as the icon's box (a unit's own icon fills it).
                std::map<std::vector<uint8_t>, int> seen;
                for (int i = 0; i < count; ++i) ++seen[set.frames[size_t(i)].pixels];
                for (int i = 0; i < count; ++i) {
                    const Grp::Frame& f = set.frames[size_t(i)];
                    if (f.width && 2 * int(f.height) < int(set.height)) iconBlank_.push_back(uint16_t(i));
                }
                if (iconBlank_.empty()) {  // (another icon set: the frame repeated most often, as before)
                    int most = 0;
                    for (const auto& [px, n] : seen) most = std::max(most, n);
                    for (int i = 0; i < count; ++i)
                        if (most > 1 && seen[set.frames[size_t(i)].pixels] == most) iconBlank_.push_back(uint16_t(i));
                }
                // (the Right Wall Missile Trap's frame is another unit's icon, the unused Infested Mine's: its picture shows)
                if (constexpr uint16_t kRightWallMissileTrap = 212; !unitIcons_ && !iconBlank_.empty() && std::find(iconBlank_.begin(), iconBlank_.end(), kRightWallMissileTrap) == iconBlank_.end())
                    iconBlank_.push_back(kRightWallMissileTrap);
                cmdIcons_ = std::move(g);
            }
        }
    }
}

const Sprite* UnitSprites::commandIcon(uint16_t unitType) {
    if (!iconsTried_ && data_) takeIconFiles(readIconFiles(*data_));
    if (!cmdIcons_ || unitType >= cmdIcons_->frames.size()) return nullptr;
    return iconFrame(*cmdIcons_, icons_, unitType);
}

const Sprite* UnitSprites::unitIcon(uint16_t unitType) {
    commandIcon(0);  // loads the icons
    if (!unitIcons_) return unitType < 228 ? commandIcon(unitType) : nullptr;  // (the frames after the units are buttons)
    if (unitType >= unitIcons_->frames.size()) return nullptr;
    const Grp::Frame& f = unitIcons_->frames[unitType];
    if (!f.width || !f.height) return nullptr;  // (an empty frame: the unit has no icon in the file; its picture shows)
    return iconFrame(*unitIcons_, unitIconSprites_, unitType);
}

bool UnitSprites::hasBlankIcon(uint16_t unitType) {
    commandIcon(0);  // loads the icons
    return std::find(iconBlank_.begin(), iconBlank_.end(), unitType) != iconBlank_.end();
}

const Sprite* UnitSprites::blankIcon() {
    commandIcon(0);  // loads the icons
    return iconBlank_.empty() ? nullptr : unitIcon(iconBlank_.front());
}

const Sprite* UnitSprites::iconFrame(const Grp& set, std::map<uint16_t, std::unique_ptr<Sprite>>& cache, uint16_t frame) {
    auto& slot = cache[frame];
    if (!slot) {
        const Grp::Frame& f = set.frames[frame];
        auto s = std::make_unique<Sprite>();
        s->width = set.width, s->height = set.height;
        s->originX = s->width / 2, s->originY = s->height / 2;
        s->rgba.assign(size_t(s->width) * s->height * 4, 0);
        for (int y = 0; y < f.height; ++y)
            for (int x = 0; x < f.width; ++x) {
                int v = f.pixels[size_t(y) * f.width + x];
                if (!v || v > 16 || f.x + x >= s->width || f.y + y >= s->height) continue;
                uint8_t* o = &s->rgba[(size_t(f.y + y) * s->width + f.x + x) * 4];
                o[0] = iconRgb_[v * 3], o[1] = iconRgb_[v * 3 + 1], o[2] = iconRgb_[v * 3 + 2], o[3] = 255;
            }
        slot = std::move(s);
    }
    return slot.get();
}

const Sprite* UnitSprites::unitSprite(uint16_t unitType, uint8_t owner, const Tileset& ts) {
    if (spriteTileset_ != &ts) sprites_.clear(), rgbSprites_.clear(), spriteTileset_ = &ts;
    owner = std::min<uint8_t>(owner, 11);
    auto key = std::make_pair(unitType, colorRow_[owner]);  // (players of one color share the picture)
    auto it = sprites_.find(key);
    if (it != sprites_.end()) return it->second.get();
    return (sprites_[key] = makeUnitSprite(unitType, owner, ts)).get();
}

const Sprite* UnitSprites::unitSpriteRgb(uint16_t unitType, uint32_t teamRgb, const Tileset& ts) {
    if (spriteTileset_ != &ts) sprites_.clear(), rgbSprites_.clear(), spriteTileset_ = &ts;
    teamRgb &= 0xFFFFFF;
    auto key = std::make_pair(unitType, teamRgb);
    if (auto it = rgbSprites_.find(key); it != rgbSprites_.end()) return it->second.get();
    teamRgb_ = int64_t(teamRgb);
    std::unique_ptr<Sprite> s = makeUnitSprite(unitType, 0, ts);
    teamRgb_ = -1;
    return (rgbSprites_[key] = std::move(s)).get();
}

std::unique_ptr<Sprite> UnitSprites::makeUnitSprite(uint16_t unitType, uint8_t owner, const Tileset& ts) {
    std::unique_ptr<Sprite> s;
    int image = imageFor(unitType);
    if (const Grp* g = grp(image)) {
        s = std::make_unique<Sprite>();
        int sub = unitType < unitSubunit_.size() && unitSubunit_[unitType] != kNoUnit ? tableImage(unitSubunit_[unitType]) : -1;
        const Grp* sg = grp(sub);
        // Room for the turret's offset, the shadow's and the overlays' (each up to a box away).
        int w = g->width, h = g->height;
        for (const auto* list : {&script(image).under, &script(image).over})
            for (const auto& o : *list)
                if (const Grp* og = grp(o.image)) w = std::max(w, og->width + 2 * std::abs(o.x)), h = std::max(h, og->height + 2 * std::abs(o.y));
        if (sg) w = std::max(w, sg->width + 64), h = std::max(h, sg->height + 64);
        s->width = w, s->height = h;
        s->originX = s->width / 2, s->originY = s->height / 2;
        s->rgba.assign(size_t(s->width) * s->height * 4, 0);
        // Turning graphics: the frame in a facing set (facingSet), from the set Init shows; others their Init frame.
        // Face down-right (direction 12 of 32) unless units.dat fixes a direction.
        const int dir = unitDirection_[unitType] < 32 ? unitDirection_[unitType] : 12;
        auto frameFor = [&](int img, bool& flip) {
            flip = false;
            if (!turns(img)) return flip = script(img).startFlipped, script(img).initFrame;  // (noPicture_ is past images.dat's)
            const int set = facingSet(img);
            return script(img).initFrame / set * set + facingIndex(img, dir, flip);
        };
        bool flip = false;
        const int frame = frameFor(image, flip);
        // Painter's order: the unit, its turret at the base's special-overlay offset, the overlays on top
        // (glows added to what is under them), then shadows, which only fill empty pixels.
        auto at = [&](const ImageScript::Overlay& o) { return std::pair{flip ? -o.x : o.x, o.y}; };
        drawImage(*s, image, frame, flip, owner, ts);
        if (sg) {
            bool sflip = false;
            const int sframe = frameFor(sub, sflip);
            auto [tx, ty] = specialOffset(image, frame);
            drawImage(*s, sub, sframe, sflip, owner, ts, flip ? -tx : tx, ty);
        }
        for (const auto& o : script(image).over) {
            auto [ox, oy] = at(o);
            bool oflip = false;
            const int of = frameFor(o.image, oflip);
            drawImage(*s, o.image, of, oflip, owner, ts, ox, oy, drawFunction(o.image) == 9 ? Blend::Glow : Blend::Normal);
        }
        for (const auto& o : script(image).under) {
            if (!isShadow(o.image)) continue;
            auto [ox, oy] = at(o);
            drawImage(*s, o.image, frame, flip, owner, ts, ox, oy, Blend::Shadow);
        }
    }
    return s;
}

// --- Map rendering --------------------------------------------------------------------------------

void drawUnits(Image& image, const std::vector<Unit>& units, UnitSprites& sprites, const Tileset& ts, int downscale) {
    downscale = std::max(downscale, 1);
    std::vector<const Unit*> order;
    for (const auto& u : units) order.push_back(&u);
    std::stable_sort(order.begin(), order.end(), [](const Unit* a, const Unit* b) { return a->y < b->y; });
    for (const Unit* u : order) {
        const Sprite* s = sprites.unitSprite(u->type, u->owner, ts);
        if (!s) continue;
        int left = u->x - s->originX, top = u->y - s->originY;
        for (int y = 0; y < s->height; ++y)
            for (int x = 0; x < s->width; ++x) {
                const uint8_t* src = &s->rgba[(size_t(y) * s->width + x) * 4];
                if (!src[3]) continue;
                int px = (left + x) / downscale, py = (top + y) / downscale;
                if (left + x < 0 || top + y < 0 || px >= image.width || py >= image.height) continue;
                uint8_t* d = &image.rgba[(size_t(py) * image.width + px) * 4];
                for (int k = 0; k < 3; ++k) d[k] = uint8_t((src[k] * src[3] + d[k] * (255 - src[3])) / 255);
                d[3] = 255;
            }
    }
}

}  // namespace stardraft
