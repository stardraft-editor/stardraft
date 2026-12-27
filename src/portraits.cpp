#include "stardraft/portraits.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>

#include "stardraft/game_data.h"
#include "vpx/vp8dx.h"
#include "vpx/vpx_decoder.h"

namespace stardraft {

namespace {

// --- WebM (Matroska): just enough of it to find the video track and its frames ---------------------------------

struct Ebml {
    std::span<const uint8_t> d;
    size_t p = 0;
    bool ok = true;
    // A variable-length number; `keepMarker`: element IDs keep their length bits.
    uint64_t vint(bool keepMarker) {
        if (p >= d.size()) return ok = false, 0;
        const uint8_t first = d[p];
        int len = 1;
        while (len <= 8 && !(first & (0x80 >> (len - 1)))) ++len;
        if (len > 8 || p + size_t(len) > d.size()) return ok = false, 0;
        uint64_t v = keepMarker ? first : first & (0xFF >> len);
        for (int i = 1; i < len; ++i) v = v << 8 | d[p + size_t(i)];
        p += size_t(len);
        if (!keepMarker && v == (uint64_t(1) << (7 * len)) - 1) v = UINT64_MAX;  // unknown size
        return v;
    }
};
uint64_t readUint(std::span<const uint8_t> d) {
    uint64_t v = 0;
    for (uint8_t b : d) v = v << 8 | b;
    return v;
}

struct WebmTrack {
    uint64_t number = 0;
    std::string codec;
    int width = 0, height = 0;
    bool video = false;
};
struct WebmFrames {
    std::vector<WebmTrack> tracks;
    std::vector<std::pair<uint64_t, std::span<const uint8_t>>> blocks;  // track number, frame data
    std::vector<int64_t> times;   // of each block, in ticks
    std::vector<std::span<const uint8_t>> alphas;  // of each block: its picture's transparency, a video frame of its own (empty: none)
    uint64_t cluster = 0, tick = 1000000;  // the cluster's time; a tick in nanoseconds
};

constexpr uint32_t kSegment = 0x18538067, kCluster = 0x1F43B675, kTracks = 0x1654AE6B, kTrackEntry = 0xAE, kTrackNumber = 0xD7,
                   kCodecId = 0x86, kVideo = 0xE0, kPixelWidth = 0xB0, kPixelHeight = 0xBA, kTrackType = 0x83, kSimpleBlock = 0xA3,
                   kBlockGroup = 0xA0, kBlock = 0xA1, kInfo = 0x1549A966, kTick = 0x2AD7B1, kClusterTime = 0xE7,
                   kBlockAdditions = 0x75A1, kBlockMore = 0xA6, kBlockAdditional = 0xA5;

// `at`: the track in out.tracks that the elements are of (-1: none). No WebM file is more than `kDeepest` elements deep; a damaged one can be.
constexpr int kDeepest = 12;
void parseLevel(std::span<const uint8_t> d, WebmFrames& out, int at, int depth = 0) {
    if (depth > kDeepest) return;
    Ebml e{d};
    while (e.ok && e.p < d.size()) {
        const uint64_t id = e.vint(true), size = e.vint(false);
        if (!e.ok) break;
        const size_t len = size == UINT64_MAX ? d.size() - e.p : size_t(std::min<uint64_t>(size, d.size() - e.p));
        const auto body = d.subspan(e.p, len);
        WebmTrack* const track = at < 0 ? nullptr : &out.tracks[size_t(at)];  // (a new track moves them)
        switch (id) {
        case kSegment:
        case kCluster:
        case kInfo:
        case kTracks:
        case kBlockGroup:
        case kBlockAdditions:
        case kBlockMore: parseLevel(body, out, at, depth + 1); break;
        case kBlockAdditional:  // (after its block in the group)
            if (!out.alphas.empty()) out.alphas.back() = body;
            break;
        case kTrackEntry:
            if (track) break;  // (a track has none in it)
            out.tracks.push_back({});
            parseLevel(body, out, int(out.tracks.size()) - 1, depth + 1);
            break;
        case kVideo:
            if (track) track->video = true, parseLevel(body, out, at, depth + 1);
            break;
        case kTick: out.tick = std::max<uint64_t>(1, readUint(body)); break;
        case kClusterTime: out.cluster = readUint(body); break;
        case kTrackNumber:
            if (track) track->number = readUint(body);
            break;
        case kTrackType:
            if (track && readUint(body) == 1) track->video = true;
            break;
        case kCodecId:
            if (track) track->codec.assign(body.begin(), body.end());
            break;
        case kPixelWidth:
            if (track) track->width = int(readUint(body));
            break;
        case kPixelHeight:
            if (track) track->height = int(readUint(body));
            break;
        case kSimpleBlock:
        case kBlock: {
            Ebml b{body};
            const uint64_t tn = b.vint(false);
            if (b.ok && b.p + 3 <= body.size() && !(body[b.p + 2] & 0x06)) {  // no lacing
                out.blocks.push_back({tn, body.subspan(b.p + 3)}), out.alphas.emplace_back();
                out.times.push_back(int64_t(out.cluster) + int16_t(uint16_t(body[b.p] << 8 | body[b.p + 1])));
            }
            break;
        }
        }
        e.p += len;
    }
}

uint8_t clamp8(int v) { return uint8_t(std::clamp(v, 0, 255)); }

}  // namespace

bool decodeWebm(std::span<const uint8_t> file, PortraitVideo& out, std::string& error, size_t most, bool alpha, int width, const std::function<bool(std::vector<uint8_t>)>& each) {
    bool some = false;  // (`each` got one)
    int firstW = 0, firstH = 0;  // (a frame of another size is left out: all pictures of a video have one)
    WebmFrames w;
    parseLevel(file, w, -1);
    const WebmTrack* video = nullptr;
    for (const auto& t : w.tracks)
        if (t.codec == "V_VP9" || t.codec == "V_VP8") video = &t;
    if (!video) return error = "no VP8 or VP9 video in the file", false;
    vpx_codec_ctx_t ctx;
    if (vpx_codec_dec_init(&ctx, video->codec == "V_VP9" ? vpx_codec_vp9_dx() : vpx_codec_vp8_dx(), nullptr, 0) != VPX_CODEC_OK)
        return error = "cannot start the video decoder", false;
    vpx_codec_ctx_t clear;
    alpha = alpha && std::any_of(w.alphas.begin(), w.alphas.end(), [](const auto& a) { return !a.empty(); }) &&
            vpx_codec_dec_init(&clear, video->codec == "V_VP9" ? vpx_codec_vp9_dx() : vpx_codec_vp8_dx(), nullptr, 0) == VPX_CODEC_OK;
    out = {};
    int64_t first = 0, last = 0, count = 0;
    for (size_t i = 0; i < w.blocks.size(); ++i)
        if (w.blocks[i].first == video->number) last = w.times[i], first = count++ ? first : last;
    if (count > 1 && last > first) out.fileFps = double(count - 1) * 1e9 / (double(last - first) * double(w.tick));
    for (size_t i = 0; i < w.blocks.size(); ++i) {
        const auto& [track, data] = w.blocks[i];
        if (track != video->number) continue;
        if (out.frames.size() * size_t(out.width) * size_t(out.height) * 4 >= most) {
            out.whole = false;
            break;
        }
        if (vpx_codec_decode(&ctx, data.data(), unsigned(data.size()), nullptr, 0) != VPX_CODEC_OK) {
            error = std::string("video: ") + vpx_codec_error(&ctx);
            continue;
        }
        vpx_codec_iter_t it = nullptr;
        while (const vpx_image_t* img = vpx_codec_get_frame(&ctx, &it)) {
            const int W = int(img->d_w), H = int(img->d_h);
            if (!firstW) firstW = W, firstH = H;
            if (W != firstW || H != firstH) continue;
            out.width = W, out.height = H;
            std::vector<uint8_t> rgba(size_t(W) * H * 4);
            const bool rgb = img->cs == VPX_CS_SRGB;  // 4:4:4 RGB: the planes are G, B, R
            const int xs = int(img->x_chroma_shift), ys = int(img->y_chroma_shift);
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x) {
                    const int a = img->planes[0][y * img->stride[0] + x];
                    const int b = img->planes[1][(y >> ys) * img->stride[1] + (x >> xs)];
                    const int c = img->planes[2][(y >> ys) * img->stride[2] + (x >> xs)];
                    uint8_t* o = &rgba[(size_t(y) * W + x) * 4];
                    if (rgb) {
                        o[0] = uint8_t(c), o[1] = uint8_t(a), o[2] = uint8_t(b);
                    } else {  // BT.601, limited range
                        const int Y = (a - 16) * 298, U = b - 128, V = c - 128;
                        o[0] = clamp8((Y + 409 * V + 128) >> 8), o[1] = clamp8((Y - 100 * U - 208 * V + 128) >> 8), o[2] = clamp8((Y + 516 * U + 128) >> 8);
                    }
                    o[3] = 255;
                }
            if (const int k = width > 0 && !alpha ? (W + width - 1) / width : 1; k > 1 && H / k > 0) {  // (each pixel the mean of k x k)
                out.width = W / k, out.height = H / k;
                std::vector<uint8_t> less(size_t(out.width) * size_t(out.height) * 4, 255);
                for (int y = 0; y < out.height; ++y)
                    for (int x = 0; x < out.width; ++x)
                        for (int c = 0; c < 3; ++c) {
                            int sum = 0;
                            for (int sy = 0; sy < k; ++sy)
                                for (int sx = 0; sx < k; ++sx) sum += rgba[(size_t(y * k + sy) * W + size_t(x * k + sx)) * 4 + size_t(c)];
                            less[(size_t(y) * size_t(out.width) + size_t(x)) * 4 + size_t(c)] = uint8_t(sum / (k * k));
                        }
                rgba = std::move(less);
            }
            out.frames.push_back(std::move(rgba));
        }
        if (each && !alpha) {
            bool more = true;
            for (auto& f : out.frames) more = more && each(std::move(f)), some = true;
            out.frames.clear();
            if (!more) break;
        }
        if (!alpha || w.alphas[i].empty() || out.frames.empty() || vpx_codec_decode(&clear, w.alphas[i].data(), unsigned(w.alphas[i].size()), nullptr, 0) != VPX_CODEC_OK) continue;
        it = nullptr;
        while (const vpx_image_t* img = vpx_codec_get_frame(&clear, &it)) {  // (its brightness is the alpha)
            if (int(img->d_w) != out.width || int(img->d_h) != out.height) continue;
            for (int y = 0; y < out.height; ++y)
                for (int x = 0; x < out.width; ++x) out.frames.back()[(size_t(y) * size_t(out.width) + size_t(x)) * 4 + 3] = img->planes[0][y * img->stride[0] + x];
        }
    }
    vpx_codec_destroy(&ctx);
    if (alpha) vpx_codec_destroy(&clear);
    if (out.frames.empty() && !some) return error = error.empty() ? "no frames" : error, false;
    static std::atomic<uint64_t> next{1};
    out.serial = next++;
    error.clear();
    return true;
}

bool readPortraitFile(const GameData& data, const std::string& path, int index, GraphicsQuality quality, bool carbot, Bytes& out,
                      std::string& error) {
    // portdata.tbl writes "tmarine\TMaFid0"; the files add one digit: tmafid00.webm, tmafid01.webm, ...
    const std::string name = "portrait\\" + path + std::to_string(index) + ".webm";
    std::vector<std::string> tries;
    if (carbot) tries.push_back("Carbot\\" + name);
    tries.push_back(quality == GraphicsQuality::SD ? "SD\\" + name : quality == GraphicsQuality::HD2 ? "HD2\\" + name : name);
    tries.push_back(name);
    tries.push_back(name.substr(0, name.size() - 5) + ".smk");  // (StarCraft 1.16.1, a mod's portraits)
    for (const auto& t : tries)
        if (data.readFile(t, out, error)) return true;
    return false;
}

bool loadPortrait(const GameData& data, const std::string& path, int index, GraphicsQuality quality, bool carbot, PortraitVideo& out,
                  std::string& error) {
    Bytes file;
    if (!readPortraitFile(data, path, index, quality, carbot, file, error)) return false;
    return file.size() >= 3 && std::memcmp(file.data(), "SMK", 3) == 0 ? decodeSmacker(file, out, error) : decodeWebm(file, out, error);
}

}  // namespace stardraft
