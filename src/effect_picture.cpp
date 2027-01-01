// Pictures into dots (effect_picture.h). A dot is painted over what is below it, so a picture is a stack of dots. The
// search adds the dot that lowers the error most, takes the ones out that do little, and then tries each dot's place in
// the stack again with what is below and above it. No random choice depends on the time or on the threads: the same
// picture gives the same dots.

#include "stardraft/effect_picture.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <map>
#include <tuple>
#include <mutex>
#include <numeric>
#include <thread>

#include "effect_picture_kit.h"
#include "stardraft/media.h"

#if defined(_M_X64) || defined(__SSE2__)
#include <emmintrin.h>
#define STARDRAFT_SSE 1
#endif

namespace stardraft {

void fixEffectPictureSettings(EffectPictureSettings& s) {
    s.size = std::clamp(s.size, kEffectPictureMinSize, kEffectPictureMaxSize);
    s.balance = std::clamp(s.balance, 0, 100);
    s.brightness = std::clamp(s.brightness, -100, 100), s.contrast = std::clamp(s.contrast, -100, 100), s.saturation = std::clamp(s.saturation, -100, 100);
    s.hue = std::clamp(s.hue, -180, 180);
    s.dots = std::clamp(s.dots, 50, kEffectPictureDots);
    s.frames = std::clamp(s.frames, 1, kEffectPictureFrames);
    s.speed = std::clamp(s.speed, 25, 400);
    if (int(s.look) > 2) s.look = PictureFor::Both;
    s.cropX = std::max(0, s.cropX), s.cropY = std::max(0, s.cropY), s.cropWidth = std::max(0, s.cropWidth), s.cropHeight = std::max(0, s.cropHeight);
    if (!s.cropWidth || !s.cropHeight) s.cropX = s.cropY = s.cropWidth = s.cropHeight = 0;
}

size_t EffectPicture::moves() const {
    size_t n = 0;
    for (const auto& f : frames) n += f.size();
    return n;
}

// --- The picture before the search --------------------------------------------------------------------------------------

namespace {

constexpr int kLikeBackground = 60;  // (the sum of the differences of red, green and blue)

// The color of a plain background: what most of the edge of the picture has. False: the picture has no such color.
bool plainBackground(const std::vector<uint8_t>& px, int w, int h, std::array<int, 3>& color) {
    std::map<int, std::array<int, 4>> seen;  // (by the color's high bits: the sum of the colors, and the count)
    int edge = 0;
    const auto each = [&](const auto& f) {
        for (int x = 0; x < w; ++x) f(x), f((h - 1) * w + x);
        for (int y = 1; y + 1 < h; ++y) f(y * w), f(y * w + w - 1);
    };
    each([&](int i) {
        const uint8_t* s = &px[size_t(i) * 4];
        ++edge;
        if (s[3] < 128) return;
        auto& c = seen[(s[0] >> 5) << 6 | (s[1] >> 5) << 3 | s[2] >> 5];
        c[0] += s[0], c[1] += s[1], c[2] += s[2], ++c[3];
    });
    const std::array<int, 4>* most = nullptr;
    for (const auto& [k, c] : seen)
        if (!most || c[3] > (*most)[3]) most = &c;
    if (!most) return false;
    color = {(*most)[0] / (*most)[3], (*most)[1] / (*most)[3], (*most)[2] / (*most)[3]};
    int like = 0;
    each([&](int i) {
        const uint8_t* s = &px[size_t(i) * 4];
        like += s[3] >= 128 && std::abs(s[0] - color[0]) + std::abs(s[1] - color[1]) + std::abs(s[2] - color[2]) <= kLikeBackground;
    });
    return like * 2 > edge;
}

// The background goes: what has its color and is joined to the edge of the picture.
void cutBackground(std::vector<uint8_t>& px, int w, int h, const std::array<int, 3>& color) {
    std::vector<uint8_t> out(size_t(w) * h, 0);
    std::vector<int> todo;
    const auto add = [&](int x, int y) {
        const size_t i = size_t(y) * w + x;
        if (out[i]) return;
        const uint8_t* s = &px[i * 4];
        if (s[3] >= 128 && std::abs(s[0] - color[0]) + std::abs(s[1] - color[1]) + std::abs(s[2] - color[2]) > kLikeBackground) return;
        out[i] = 1, todo.push_back(int(i));
    };
    for (int x = 0; x < w; ++x) add(x, 0), add(x, h - 1);
    for (int y = 0; y < h; ++y) add(0, y), add(w - 1, y);
    while (!todo.empty()) {
        const int x = todo.back() % w, y = todo.back() / w;
        todo.pop_back();
        if (x > 0) add(x - 1, y);
        if (x + 1 < w) add(x + 1, y);
        if (y > 0) add(x, y - 1);
        if (y + 1 < h) add(x, y + 1);
    }
    for (size_t i = 0; i < out.size(); ++i)
        if (out[i]) px[4 * i + 3] = 0;
}

void adjustColors(std::vector<uint8_t>& px, const EffectPictureSettings& s, float grey) {
    const float light = 1 + s.brightness / 100.0f, contrast = s.contrast >= 0 ? 1 + s.contrast / 50.0f : 1 + s.contrast / 100.0f,
                sat = s.saturation >= 0 ? 1 + s.saturation / 50.0f : 1 + s.saturation / 100.0f, a = -s.hue * 3.14159265f / 180, c = std::cos(a), n = std::sin(a);
    if (light == 1 && contrast == 1 && sat == 1 && !s.hue) return;
    for (size_t i = 0; i + 3 < px.size(); i += 4) {
        float v[3];
        for (int k = 0; k < 3; ++k) v[k] = (px[i + k] * light - grey * light) * contrast + grey * light;
        // (the color round the grey axis: YIQ)
        const float y = 0.299f * v[0] + 0.587f * v[1] + 0.114f * v[2], p = 0.596f * v[0] - 0.274f * v[1] - 0.322f * v[2], q = 0.211f * v[0] - 0.523f * v[1] + 0.312f * v[2];
        const float p2 = (p * c - q * n) * sat, q2 = (p * n + q * c) * sat;
        const float o[3] = {y + 0.956f * p2 + 0.621f * q2, y - 0.272f * p2 - 0.647f * q2, y - 1.106f * p2 + 1.703f * q2};
        for (int k = 0; k < 3; ++k) px[i + k] = uint8_t(std::clamp(o[k] + 0.5f, 0.0f, 255.0f));
    }
}

// Another size: the mean of the area below each pixel (larger: linear between the pixels).
std::vector<uint8_t> resized(const std::vector<uint8_t>& px, int w, int h, int w2, int h2) {
    struct Part {
        int at;
        float weight;
    };
    const auto parts = [](int from, int to) {
        std::vector<std::vector<Part>> out(static_cast<size_t>(to));
        const double k = double(from) / to, reach = std::max(1.0, k);
        for (int i = 0; i < to; ++i) {
            const double mid = (i + 0.5) * k - 0.5;
            float sum = 0;
            for (int j = int(std::floor(mid - reach)); j <= int(std::ceil(mid + reach)); ++j) {
                const float weight = float(std::max(0.0, 1 - std::abs(j - mid) / reach));
                if (weight > 0 && j >= 0 && j < from) out[size_t(i)].push_back({j, weight}), sum += weight;
            }
            for (auto& p : out[size_t(i)]) p.weight /= sum;
        }
        return out;
    };
    const auto across = parts(w, w2), down = parts(h, h2);
    std::vector<float> mid(size_t(w2) * h * 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w2; ++x)
            for (const auto& p : across[size_t(x)]) {
                const uint8_t* s = &px[(size_t(y) * w + p.at) * 4];
                float* d = &mid[(size_t(y) * w2 + x) * 4];
                const float a = s[3] * p.weight;
                d[0] += s[0] * a, d[1] += s[1] * a, d[2] += s[2] * a, d[3] += a;
            }
    std::vector<uint8_t> out(size_t(w2) * h2 * 4);
    for (int y = 0; y < h2; ++y)
        for (int x = 0; x < w2; ++x) {
            float v[4] = {};
            for (const auto& p : down[size_t(y)])
                for (int k = 0; k < 4; ++k) v[k] += mid[(size_t(p.at) * w2 + x) * 4 + k] * p.weight;
            uint8_t* d = &out[(size_t(y) * w2 + x) * 4];
            for (int k = 0; k < 3; ++k) d[k] = v[3] > 0 ? uint8_t(std::clamp(v[k] / v[3] + 0.5f, 0.0f, 255.0f)) : 0;
            d[3] = uint8_t(std::clamp(v[3] + 0.5f, 0.0f, 255.0f));
        }
    return out;
}

constexpr int kCycleMs = 42;  // a game frame at the speed Fastest

}  // namespace

PictureFrames preparePicture(const PictureFrames& source, const EffectPictureSettings& settings, int& cycles) {
    EffectPictureSettings s = settings;
    fixEffectPictureSettings(s);
    PictureFrames out;
    cycles = 2;
    const size_t have = source.rgba.size();
    if (!have || source.width <= 0 || source.height <= 0) return out;
    int x0 = 0, y0 = 0, w = source.width, h = source.height;
    if (s.cropWidth) {
        x0 = std::min(s.cropX, w - 1), y0 = std::min(s.cropY, h - 1);
        w = std::min(s.cropWidth, w - x0), h = std::min(s.cropHeight, h - y0);
    }
    // Which frames: at even times, two game frames each at least.
    std::vector<int> begin;
    int total = 0;
    for (size_t i = 0; i < have; ++i) begin.push_back(total), total += std::max(10, i < source.ms.size() ? source.ms[i] : 100);
    std::vector<size_t> pick{0};
    if (have > 1) {
        const double time = total * 100.0 / s.speed;
        const int n = std::clamp(std::min({s.frames, int(have), int(time / kCycleMs / 2)}), 1, kEffectPictureFrames);
        pick.clear();
        for (int k = 0; k < n; ++k) {
            const double at = double(total) * k / n + 1e-6;
            pick.push_back(size_t(std::upper_bound(begin.begin(), begin.end(), at, [](double t, int b) { return t < b; }) - begin.begin()) - 1);
        }
        cycles = std::clamp(int(std::lround(time / n / kCycleMs)), 2, 1000);  // (parse takes at most 1000)
    }
    std::vector<std::vector<uint8_t>> cut;
    int l = w, t = h, r = 0, b = 0;
    std::array<int, 3> back{};
    bool cutOut = false;
    for (const size_t f : pick) {
        std::vector<uint8_t> px(size_t(w) * h * 4);
        for (int y = 0; y < h; ++y) std::memcpy(&px[size_t(y) * w * 4], &source.rgba[f][(size_t(y0 + y) * source.width + x0) * 4], size_t(w) * 4);
        if (cut.empty() && !s.background) cutOut = plainBackground(px, w, h, back);  // (one color for all frames)
        if (cutOut) cutBackground(px, w, h, back);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (px[(size_t(y) * w + x) * 4 + 3] >= 128) l = std::min(l, x), t = std::min(t, y), r = std::max(r, x + 1), b = std::max(b, y + 1);
        cut.push_back(std::move(px));
    }
    if (r <= l) return out;  // (nothing to see)
    double sum = 0, count = 0;  // the mean light, for the contrast
    for (const auto& px : cut)
        for (size_t i = 0; i + 3 < px.size(); i += 4 * 7)
            if (px[i + 3] >= 128) sum += 0.299 * px[i] + 0.587 * px[i + 1] + 0.114 * px[i + 2], ++count;
    if (s.pixels && std::max(r - l, b - t) * 2 <= s.size) out.block = std::min(96, s.size / std::max(r - l, b - t));  // (pixel art: its own pixels; one rectangle covers 96 at most)
    const double k = out.block ? double(out.block) : double(s.size) / std::max(r - l, b - t);
    out.width = std::max(1, int(std::lround((r - l) * k))), out.height = std::max(1, int(std::lround((b - t) * k)));
    for (auto& px : cut) {
        std::vector<uint8_t> part(size_t(r - l) * (b - t) * 4);
        for (int y = t; y < b; ++y) std::memcpy(&part[size_t(y - t) * (r - l) * 4], &px[(size_t(y) * w + l) * 4], size_t(r - l) * 4);
        px = {};
        std::vector<uint8_t> small;
        if (out.block) {
            small.resize(size_t(out.width) * out.height * 4);
            for (int y = 0; y < out.height; ++y)
                for (int x = 0; x < out.width; ++x) std::memcpy(&small[(size_t(y) * out.width + x) * 4], &part[(size_t(y / out.block) * (r - l) + x / out.block) * 4], 4);
        } else {
            small = resized(part, r - l, b - t, out.width, out.height);
        }
        adjustColors(small, s, count > 0 ? float(sum / count) : 128.0f);
        out.rgba.push_back(std::move(small)), out.ms.push_back(cycles * kCycleMs);
    }
    return out;
}

// --- The search ----------------------------------------------------------------------------------------------------------

namespace {

#ifdef STARDRAFT_SSE
struct F4 {
    __m128 v;
    static F4 load(const float* p) { return {_mm_loadu_ps(p)}; }
    static F4 all(float f) { return {_mm_set1_ps(f)}; }
    void store(float* p) const { _mm_storeu_ps(p, v); }
    F4 operator+(F4 o) const { return {_mm_add_ps(v, o.v)}; }
    F4 operator-(F4 o) const { return {_mm_sub_ps(v, o.v)}; }
    F4 operator*(F4 o) const { return {_mm_mul_ps(v, o.v)}; }
    F4 alpha() const { return {_mm_shuffle_ps(v, v, 0xFF)}; }
    float sum() const {
        const __m128 a = _mm_add_ps(v, _mm_movehl_ps(v, v));
        return _mm_cvtss_f32(_mm_add_ss(a, _mm_shuffle_ps(a, a, 1)));
    }
};
#else
struct F4 {
    float v[4];
    static F4 load(const float* p) { return {{p[0], p[1], p[2], p[3]}}; }
    static F4 all(float f) { return {{f, f, f, f}}; }
    void store(float* p) const { std::memcpy(p, v, sizeof v); }
    F4 operator+(F4 o) const { return {{v[0] + o.v[0], v[1] + o.v[1], v[2] + o.v[2], v[3] + o.v[3]}}; }
    F4 operator-(F4 o) const { return {{v[0] - o.v[0], v[1] - o.v[1], v[2] - o.v[2], v[3] - o.v[3]}}; }
    F4 operator*(F4 o) const { return {{v[0] * o.v[0], v[1] * o.v[1], v[2] * o.v[2], v[3] * o.v[3]}}; }
    F4 alpha() const { return all(v[3]); }
    float sum() const { return v[0] + v[1] + v[2] + v[3]; }
};
#endif

struct Random {  // (xorshift: the same numbers on each computer)
    uint64_t s;
    explicit Random(uint64_t seed) : s(seed * 0x9E3779B97F4A7C15ull + 0x1234567) {}
    uint32_t next() {
        s ^= s << 13, s ^= s >> 7, s ^= s << 17;
        return uint32_t(s >> 32);
    }
    int below(int n) { return n <= 1 ? 0 : int((uint64_t(next()) * uint64_t(n)) >> 32); }
};

// Workers that stay for one conversion.
class Workers {
public:
    Workers() {
        const int n = int(std::clamp(std::thread::hardware_concurrency(), 2u, 16u)) - 1;
        for (int i = 0; i < n; ++i) threads_.emplace_back([this] { work(); });
    }
    ~Workers() {
        {
            std::lock_guard<std::mutex> g(lock_);
            stop_ = true;
        }
        wake_.notify_all();
        for (auto& t : threads_) t.join();
    }
    void run(int n, const std::function<void(int)>& f) {
        if (n <= 1) {
            for (int i = 0; i < n; ++i) f(i);
            return;
        }
        {
            std::lock_guard<std::mutex> g(lock_);
            job_ = &f, count_ = n, next_ = 0, left_ = n, ++turn_;
        }
        wake_.notify_all();
        take(f);
        std::unique_lock<std::mutex> g(lock_);
        done_.wait(g, [this] { return left_ == 0 && busy_ == 0; });
        job_ = nullptr;
    }

private:
    void take(const std::function<void(int)>& f) {
        for (;;) {
            const int i = next_.fetch_add(1);
            if (i >= count_) return;
            f(i);
            std::lock_guard<std::mutex> g(lock_);
            if (--left_ == 0) done_.notify_all();
        }
    }
    void work() {
        uint64_t seen = 0;
        for (;;) {
            const std::function<void(int)>* f;
            {
                std::unique_lock<std::mutex> g(lock_);
                wake_.wait(g, [&] { return stop_ || (turn_ != seen && job_); });
                if (stop_) return;
                seen = turn_, f = job_, ++busy_;
            }
            take(*f);
            std::lock_guard<std::mutex> g(lock_);
            if (--busy_ == 0) done_.notify_all();
        }
    }
    std::vector<std::thread> threads_;
    std::mutex lock_;
    std::condition_variable wake_, done_;
    const std::function<void(int)>* job_ = nullptr;
    int count_ = 0, left_ = 0, busy_ = 0;
    std::atomic<int> next_{0};
    uint64_t turn_ = 0;
    bool stop_ = false;
};

// The search has one or two planes: the picture in HD (made smaller for Both) and in SD.
struct Kind {
    EffectPictureDot dot;
    DotArt art[2];
    float mean[2][3] = {};  // the color
    int area = 0;
    std::vector<uint16_t> inside;  // pixels of plane 0's art (or 1's) that are mostly covered: a dot is put with one of them on a pixel
    int insidePlane = 0;
};
struct Place {
    int kind = -1, x = 0, y = 0;
    bool operator==(const Place&) const = default;
};
struct Target {
    std::vector<DotPixel> want;    // the color times the cover, and the cover
    std::vector<DotPixel> weight;  // how much a pixel counts
};

constexpr float kCover = 9, kOutside = 5;  // the cover's part of the error, and paint outside the picture

struct Search {
    const PictureKit::Impl& kit;
    Workers& workers;
    int planes = 1, scale = 1, w = 0, h = 0;  // a plane's size; `scale`: its pixels for one map pixel
    int cx = 0, cy = 0;                       // the picture's middle, map pixels
    float gain[2] = {1, 1};
    std::vector<Kind> kinds;
    std::vector<std::vector<uint16_t>> near;  // for each of 512 colors: the kinds with the nearest mean color
    size_t size() const { return size_t(w) * h; }

    struct Canvas {
        std::vector<DotPixel> px[2];
    };
    Canvas blank() const {
        Canvas c;
        for (int p = 0; p < planes; ++p) c.px[p].assign(size(), {});
        return c;
    }
    // The part of a dot that is on the canvas.
    template <class F>
    void rows(const Place& at, int p, F f) const {
        const DotArt& a = kinds[size_t(at.kind)].art[p];
        const int x0 = at.x * scale + a.x, y0 = at.y * scale + a.y, l = std::max(0, -x0), r = std::min(a.width, w - x0);
        if (l >= r) return;
        for (int y = std::max(0, -y0), b = std::min(a.height, h - y0); y < b; ++y) f(size_t(y0 + y) * w + x0 + l, &a.px[size_t(y) * a.width + l], r - l);
    }
    void paint(Canvas& c, const Place& at) const {
        if (at.kind < 0) return;
        const F4 one = F4::all(1);
        for (int p = 0; p < planes; ++p)
            rows(at, p, [&](size_t to, const DotPixel* px, int n) {
                float* d = &c.px[p][to].r;
                for (int i = 0; i < n; ++i, d += 4) {
                    const F4 q = F4::load(&px[i].r);
                    (F4::load(d) * (one - q.alpha()) + q).store(d);
                }
            });
    }
    // The error of a dot's paint past the canvas: some effects have two parts far from each other, and one can be off it.
    float offCanvas(const Place& at) const {
        float sum = 0;
        for (int p = 0; p < planes; ++p) {
            const DotArt& a = kinds[size_t(at.kind)].art[p];
            const int x0 = at.x * scale + a.x, y0 = at.y * scale + a.y;
            if (x0 >= 0 && y0 >= 0 && x0 + a.width <= w && y0 + a.height <= h) continue;
            const auto add = [&](int y, int from, int to) {
                for (int x = from; x < to; ++x) {
                    const float c = a.px[size_t(y) * a.width + x].a;
                    sum += c * c;
                }
            };
            const int l = std::clamp(-x0, 0, a.width), r = std::clamp(w - x0, l, a.width);
            for (int y = 0; y < a.height; ++y)
                if (y0 + y < 0 || y0 + y >= h) add(y, 0, a.width);
                else add(y, 0, l), add(y, r, a.width);
        }
        return sum * kCover * kOutside * 4;  // (nothing in the picture is worth it)
    }
    // The change of the error when a dot goes on top of `c`.
    float onTop(const Canvas& c, const Target* t, const Place& at) const {
        F4 sum = F4::all(0);
        const F4 two = F4::all(2);
        for (int p = 0; p < planes; ++p)
            rows(at, p, [&](size_t to, const DotPixel* px, int n) {
                const float *b = &c.px[p][to].r, *want = &t[p].want[to].r, *weight = &t[p].weight[to].r;
                for (int i = 0; i < n; ++i, b += 4, want += 4, weight += 4) {
                    const F4 q = F4::load(&px[i].r), B = F4::load(b), d = q - q.alpha() * B;
                    sum = sum + F4::load(weight) * d * (d - two * (F4::load(want) - B));
                }
            });
        return sum.sum() + offCanvas(at);
    }
    // The same for a dot in the stack: `below` is under it, `rest` is what is missing without it, `through` how much of it shows.
    struct Inside {
        const std::vector<DotPixel>*below, *rest;
        const std::vector<float>* through;
    };
    float inStack(const Inside& s, const Target* t, const Place& at) const {
        F4 sum = F4::all(0);
        const F4 two = F4::all(2);
        for (int p = 0; p < planes; ++p)
            rows(at, p, [&](size_t to, const DotPixel* px, int n) {
                const float *b = &s.below[p][to].r, *e = &s.rest[p][to].r, *weight = &t[p].weight[to].r, *v = &s.through[p][to];
                for (int i = 0; i < n; ++i, b += 4, e += 4, weight += 4) {
                    const F4 q = F4::load(&px[i].r), d = F4::all(v[i]) * (q - q.alpha() * F4::load(b));
                    sum = sum + F4::load(weight) * d * (d - two * F4::load(e));
                }
            });
        return sum.sum() + offCanvas(at);
    }
    bool on(const Place& p) const { return p.x >= 0 && p.y >= 0 && p.x * scale < w && p.y * scale < h; }
    Target target(const std::vector<uint8_t>& rgba, int pw, int ph, int plane) const;
    float meanError(const Canvas& c, const Target* t, int plane) const;
    void addKinds(const std::vector<EffectPictureDot>& dots, const std::vector<uint32_t>& colors);
    std::vector<Place> stack(const Target* t, int n, uint64_t seed, const std::function<bool(float, const std::vector<Place>&)>& progress) const;
    template <class F>
    Place better(Place best, float& value, F cost) const;  // small steps to the sides
    // One pass over all layers, the lowest first. `keepKinds`: only their places change; a layer that helps nowhere hides
    // (kind < 0: ~kind is its kind).
    int pass(std::vector<Place>& layers, const Target* t, bool keepKinds, float stay, int tries, uint64_t seed) const;
    std::vector<Place> without(const std::vector<Place>& layers, const Target* t, int n) const;
};

Target Search::target(const std::vector<uint8_t>& rgba, int pw, int ph, int plane) const {
    Target t;
    t.want.assign(size(), {}), t.weight.assign(size(), {0, 0, 0, kCover * kOutside});
    const int left = (w - pw) / 2, top = (h - ph) / 2;
    for (int y = 0; y < ph; ++y)
        for (int x = 0; x < pw; ++x) {
            const uint8_t* s = &rgba[(size_t(y) * pw + x) * 4];
            if (s[3] < 128) continue;
            const size_t to = size_t(top + y) * w + left + x;
            const float g = gain[plane] / 255;
            t.want[to] = {s[0] * g, s[1] * g, s[2] * g, 1};
        }
    // An edge in the picture counts more: what differs from the mean of the 5 x 5 pixels around it.
    std::vector<float> edge(size(), 0.0f);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const DotPixel& c = t.want[size_t(y) * w + x];
            if (c.a <= 0) continue;
            float s[3] = {};
            int n = 0;
            for (int j = std::max(0, y - 2); j <= std::min(h - 1, y + 2); ++j)
                for (int i = std::max(0, x - 2); i <= std::min(w - 1, x + 2); ++i) {
                    const DotPixel& q = t.want[size_t(j) * w + i];
                    s[0] += q.r, s[1] += q.g, s[2] += q.b, ++n;
                }
            const float dr = c.r - s[0] / n, dg = c.g - s[1] / n, db = c.b - s[2] / n;
            edge[size_t(y) * w + x] = std::sqrt(dr * dr + dg * dg + db * db);
        }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t at = size_t(y) * w + x;
            if (t.want[at].a <= 0) continue;
            float s = 0;
            int n = 0;
            for (int j = std::max(0, y - 1); j <= std::min(h - 1, y + 1); ++j)
                for (int i = std::max(0, x - 1); i <= std::min(w - 1, x + 1); ++i) s += edge[size_t(j) * w + i], ++n;
            const float k = 1 + 3 * std::min(1.0f, s / n / 0.15f);
            t.weight[at] = {k, k, k, kCover};
        }
    return t;
}

float Search::meanError(const Canvas& c, const Target* t, int plane) const {
    double sum = 0;
    size_t n = 0;
    for (size_t i = 0; i < size(); ++i) {
        const DotPixel &a = c.px[plane][i], &b = t[plane].want[i];
        if (b.a <= 0) continue;
        sum += double(a.r - b.r) * (a.r - b.r) + double(a.g - b.g) * (a.g - b.g) + double(a.b - b.b) * (a.b - b.b), n += 3;
    }
    return n ? float(std::sqrt(sum / double(n)) / gain[plane]) : 0.0f;
}

void Search::addKinds(const std::vector<EffectPictureDot>& dots, const std::vector<uint32_t>& colors) {
    kinds.resize(dots.size());
    workers.run(int(dots.size()), [&](int i) {
        Kind& k = kinds[size_t(i)];
        k.dot = dots[size_t(i)];
        const int64_t rgb = k.dot.color >= 0 ? int64_t(colors[size_t(k.dot.color)]) : -1;
        for (int p = 0; p < planes; ++p) {
            const DotSize s = planes == 2 ? (p == 0 ? kDotHdSmall : kDotSd) : scale == 2 ? kDotHd : kDotSd;
            k.art[p] = kit.art(k.dot, rgb, s);
            float sum[4] = {};
            for (auto& q : k.art[p].px) {
                sum[0] += q.r, sum[1] += q.g, sum[2] += q.b, sum[3] += q.a;
                q.r *= gain[p], q.g *= gain[p], q.b *= gain[p];
            }
            for (int c = 0; c < 3; ++c) k.mean[p][c] = sum[3] > 0 ? sum[c] / sum[3] : 0.0f;
            k.area += k.art[p].width * k.art[p].height;
        }
        k.insidePlane = k.art[0].empty() ? 1 : 0;
        const DotArt& a = k.art[k.insidePlane];
        float most = 0;
        for (const auto& q : a.px) most = std::max(most, q.a);
        for (size_t j = 0; j < a.px.size(); ++j)
            if (a.px[j].a > most * 0.6f) k.inside.push_back(uint16_t(j));
    });
    std::erase_if(kinds, [this](const Kind& k) {
        for (int p = 0; p < planes; ++p)
            if (k.art[p].empty() || k.art[p].width > 150 * scale || k.art[p].height > 150 * scale) return true;
        return k.inside.empty();
    });
    near.assign(512, {});
    workers.run(512, [&](int c) {
        const float want[3] = {((c >> 6) + 0.5f) / 8, (((c >> 3) & 7) + 0.5f) / 8, ((c & 7) + 0.5f) / 8};
        std::vector<std::pair<float, uint16_t>> by;
        for (size_t i = 0; i < kinds.size(); ++i) {
            float d = 0;
            for (int p = 0; p < planes; ++p)
                for (int k = 0; k < 3; ++k) d += (kinds[i].mean[p][k] - want[k]) * (kinds[i].mean[p][k] - want[k]) * gain[p] * gain[p];
            by.push_back({d, uint16_t(i)});
        }
        const size_t n = std::min<size_t>(96, by.size());
        std::partial_sort(by.begin(), by.begin() + std::ptrdiff_t(n), by.end());
        for (size_t i = 0; i < n; ++i) near[size_t(c)].push_back(by[i].second);
    });
}

template <class F>
Place Search::better(Place best, float& value, F cost) const {
    for (int step = 4; step >= 1;) {
        Place next = best;
        float v = value;
        for (const auto& [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
            const Place p{best.kind, best.x + dx * step, best.y + dy * step};
            if (!on(p)) continue;
            if (const float c = cost(p); c < v) v = c, next = p;
        }
        if (next == best) step /= 2;
        else best = next, value = v;
    }
    return best;
}

std::vector<Place> Search::stack(const Target* t, int n, uint64_t seed, const std::function<bool(float, const std::vector<Place>&)>& progress) const {
    std::vector<Place> layers;
    Canvas c = blank();
    constexpr int kCell = 16;
    const int cell = kCell * scale, across = (w + cell - 1) / cell, down = (h + cell - 1) / cell;
    std::vector<float> miss(size_t(across) * down);
    struct Found {
        Place at;
        float value = 0;
    };
    const int rounds = 3, tries = 500, most = 8;
    uint64_t turn = seed;
    for (int round = 0; round < rounds; ++round) {
        while (int(layers.size()) < n) {
            std::fill(miss.begin(), miss.end(), 0.0f);
            for (int p = 0; p < planes; ++p)
                for (int y = 0; y < h; ++y)
                    for (int x = 0; x < w; ++x) {
                        const size_t i = size_t(y) * w + x;
                        const DotPixel &a = c.px[p][i], &b = t[p].want[i], &k = t[p].weight[i];
                        const float dr = a.r - b.r, dg = a.g - b.g, db = a.b - b.b, da = a.a - b.a;
                        miss[size_t(y / cell) * across + x / cell] += k.r * (dr * dr + dg * dg + db * db) + k.a * da * da;
                    }
            std::vector<int> cells(miss.size());
            std::iota(cells.begin(), cells.end(), 0);
            const size_t many = std::min<size_t>(24, cells.size());
            std::partial_sort(cells.begin(), cells.begin() + std::ptrdiff_t(many), cells.end(), [&](int a, int b) { return miss[size_t(a)] != miss[size_t(b)] ? miss[size_t(a)] > miss[size_t(b)] : a < b; });
            std::vector<Found> found(many);
            ++turn;
            workers.run(int(many), [&](int m) {
                Random rnd(turn * 64 + uint64_t(m));
                const int cellX = cells[size_t(m)] % across * cell, cellY = cells[size_t(m)] / across * cell;
                const auto cost = [&](const Place& p) { return onTop(c, t, p); };
                std::array<Found, 6> top;
                for (int k = 0; k < tries; ++k) {
                    const int x = std::min(w - 1, cellX + rnd.below(cell)), y = std::min(h - 1, cellY + rnd.below(cell)), pl = planes == 2 ? int(rnd.next() & 1) : 0;
                    const DotPixel& want = t[pl].want[size_t(y) * w + x];
                    if (want.a <= 0) continue;
                    const auto part = [&](float v) { return std::clamp(int(v / gain[pl] * 8), 0, 7); };
                    const auto& list = near[size_t(part(want.r) * 64 + part(want.g) * 8 + part(want.b))];
                    const int kind = k % 4 == 3 ? rnd.below(int(kinds.size())) : int(list[size_t(rnd.below(int(list.size())))]);
                    const Kind& q = kinds[size_t(kind)];
                    const DotArt& a = q.art[q.insidePlane];
                    const int in = q.inside[size_t(rnd.below(int(q.inside.size())))];
                    const Place at{kind, (x - a.x - in % a.width) / scale, (y - a.y - in / a.width) / scale};
                    if (!on(at)) continue;
                    const float v = cost(at);
                    for (size_t i = 0; i < top.size(); ++i)
                        if (v < top[i].value) {
                            std::move_backward(top.begin() + std::ptrdiff_t(i), top.end() - 1, top.end()), top[i] = {at, v};
                            break;
                        }
                }
                for (auto& f : top)
                    if (f.value < 0) f.at = better(f.at, f.value, cost);
                found[size_t(m)] = *std::min_element(top.begin(), top.end(), [](const Found& a, const Found& b) { return a.value < b.value; });
            });
            std::stable_sort(found.begin(), found.end(), [](const Found& a, const Found& b) { return a.value < b.value; });
            const float best = found[0].value;
            if (best >= -0.002f) break;
            int added = 0;
            for (const auto& f : found) {
                if (f.value > best * 0.4f || int(layers.size()) >= n || added >= most) break;
                if (added && onTop(c, t, f.at) > f.value * 0.8f) continue;  // (another one is there now)
                paint(c, f.at), layers.push_back(f.at), ++added;
            }
        }
        const float done = (round + 1.0f) / (rounds + 1);
        if (progress && !progress(done, layers)) return layers;
        if (round + 1 == rounds) break;
        layers = without(layers, t, std::max(1, int(layers.size()) / 4));
        c = blank();
        for (const auto& l : layers) paint(c, l);
    }
    return layers;
}

// The stack without the `n` dots that do least in it.
std::vector<Place> Search::without(const std::vector<Place>& layers, const Target* t, int n) const {
    Canvas c = blank();
    std::vector<std::vector<DotPixel>> change(layers.size());
    for (size_t i = 0; i < layers.size(); ++i)
        for (int p = 0; p < planes; ++p)
            rows(layers[i], p, [&](size_t to, const DotPixel* px, int m) {
                for (int k = 0; k < m; ++k) {
                    DotPixel& b = c.px[p][to + size_t(k)];
                    const DotPixel d{px[k].r - b.r * px[k].a, px[k].g - b.g * px[k].a, px[k].b - b.b * px[k].a, px[k].a - b.a * px[k].a};
                    b.r += d.r, b.g += d.g, b.b += d.b, b.a += d.a;
                    change[i].push_back(d);
                }
            });
    std::vector<float> through[2];
    for (int p = 0; p < planes; ++p) through[p].assign(size(), 1.0f);
    std::vector<std::pair<float, size_t>> gainOf(layers.size());
    for (size_t i = layers.size(); i-- > 0;) {
        size_t at = 0;
        float g = offCanvas(layers[i]);
        for (int p = 0; p < planes; ++p)
            rows(layers[i], p, [&](size_t to, const DotPixel* px, int m) {
                for (int k = 0; k < m; ++k, ++at) {
                    const size_t q = to + size_t(k);
                    const float v = through[p][q];
                    const DotPixel &d = change[i][at], &a = c.px[p][q], &b = t[p].want[q], &weight = t[p].weight[q];
                    const auto part = [&](float now, float want, float dd, float ww) { return ww * (dd * v) * (dd * v - 2 * (now - want)); };
                    g += part(a.r, b.r, d.r, weight.r) + part(a.g, b.g, d.g, weight.g) + part(a.b, b.b, d.b, weight.b) + part(a.a, b.a, d.a, weight.a);
                    through[p][q] = v * (1 - px[k].a);
                }
            });
        gainOf[i] = {g, i};
    }
    std::sort(gainOf.begin(), gainOf.end());
    std::vector<uint8_t> out(layers.size(), 0);
    for (int k = 0; k < n && size_t(k) < gainOf.size(); ++k) out[gainOf[size_t(k)].second] = 1;
    std::vector<Place> left;
    for (size_t i = 0; i < layers.size(); ++i)
        if (!out[i]) left.push_back(layers[i]);
    return left;
}

int Search::pass(std::vector<Place>& layers, const Target* t, bool keepKinds, float stay, int tries, uint64_t seed) const {
    // The stack above each layer: kept at every kBlock-th layer, and made for the layers between as they come.
    constexpr size_t kBlock = 24;
    struct Above {
        std::vector<DotPixel> over[2];
        std::vector<float> through[2];
    };
    const auto cover = [&](Above& a, const Place& at) {  // `at` goes below what is in `a`
        if (at.kind < 0) return;
        for (int p = 0; p < planes; ++p)
            rows(at, p, [&](size_t to, const DotPixel* px, int m) {
                for (int k = 0; k < m; ++k) {
                    float& v = a.through[p][to + size_t(k)];
                    float* o = &a.over[p][to + size_t(k)].r;
                    (F4::load(o) + F4::all(v) * F4::load(&px[k].r)).store(o);
                    v *= 1 - px[k].a;
                }
            });
    };
    const size_t n = layers.size(), blocks = (n + kBlock - 1) / kBlock;
    std::vector<Above> kept(blocks);
    {
        Above a;
        for (int p = 0; p < planes; ++p) a.over[p].assign(size(), {}), a.through[p].assign(size(), 1.0f);
        for (size_t b = blocks; b-- > 0;) {
            kept[b] = a;
            for (size_t i = std::min(n, (b + 1) * kBlock); i-- > b * kBlock;) cover(a, layers[i]);
        }
    }
    Canvas below = blank();
    int moved = 0;
    for (size_t b = 0; b < blocks; ++b) {
        const size_t from = b * kBlock, to = std::min(n, from + kBlock);
        std::vector<Above> above(to - from);
        above.back() = std::move(kept[b]);
        for (size_t i = to - 1; i-- > from;) above[i - from] = above[i + 1 - from], cover(above[i - from], layers[i + 1]);
        for (size_t i = from; i < to; ++i) {
            Above& a = above[i - from];
            // What is missing without this layer, in a's memory: want - over - through * below.
            workers.run(planes == 2 ? 2 : 1, [&](int p) {
                float* o = &a.over[p][0].r;
                const float *want = &t[p].want[0].r, *u = &below.px[p][0].r, *v = a.through[p].data();
                for (size_t k = 0, m = size(); k < m; ++k, o += 4, want += 4, u += 4) (F4::load(want) - F4::load(o) - F4::all(v[k]) * F4::load(u)).store(o);
            });
            const Inside in{below.px, a.over, a.through};
            const Place old = layers[i];
            const float oldValue = old.kind >= 0 ? inStack(in, t, old) : 0.0f;
            const int own = old.kind >= 0 ? old.kind : ~old.kind;
            constexpr int kParts = 8;
            std::array<Place, kParts> best;
            std::array<float, kParts> value;
            workers.run(kParts, [&](int part) {
                Random rnd((seed * 4096 + i) * 16 + uint64_t(part));
                const auto cost = [&](const Place& p) { return inStack(in, t, p); };
                Place at = old;
                float v = std::min(oldValue, 0.0f);
                if (oldValue > 0) at = {keepKinds ? ~own : -1, 0, 0};
                if (part == 0 && old.kind >= 0) {  // from where it is
                    float s = oldValue;
                    const Place q = better(old, s, cost);
                    if (s < v) at = q, v = s;
                }
                Place top;
                float topValue = 0;
                for (int k = 0; k < tries; ++k) {
                    // (a pixel that this layer can show, near the dot or anywhere, where more is missing than at another one)
                    int x = 0, y = 0;
                    float most = -1;
                    const int pl = planes == 2 ? int(rnd.next() & 1) : 0;
                    for (int g = 0; g < 4; ++g) {
                        int gx, gy;
                        if (part < 4 && old.kind >= 0) gx = old.x * scale + rnd.below(49 * scale) - 24 * scale, gy = old.y * scale + rnd.below(49 * scale) - 24 * scale;
                        else gx = rnd.below(w), gy = rnd.below(h);
                        if (gx < 0 || gy < 0 || gx >= w || gy >= h) continue;
                        const size_t s = size_t(gy) * w + gx;
                        const DotPixel &e = a.over[pl][s], &k4 = t[pl].weight[s];
                        const float miss = a.through[pl][s] * (k4.r * (std::abs(e.r) + std::abs(e.g) + std::abs(e.b)) + 3 * std::abs(e.a));
                        if (t[pl].want[s].a > 0 && miss > most) most = miss, x = gx, y = gy;
                    }
                    if (most <= 0) continue;
                    int kind;
                    if (keepKinds) kind = own;
                    else {
                        const DotPixel& want = t[pl].want[size_t(y) * w + x];
                        const auto part8 = [&](float f) { return std::clamp(int(f / gain[pl] * 8), 0, 7); };
                        const auto& list = near[size_t(part8(want.r) * 64 + part8(want.g) * 8 + part8(want.b))];
                        kind = k % 4 == 3 ? rnd.below(int(kinds.size())) : int(list[size_t(rnd.below(int(list.size())))]);
                    }
                    const Kind& q = kinds[size_t(kind)];
                    const DotArt& art = q.art[q.insidePlane];
                    const int px = q.inside[size_t(rnd.below(int(q.inside.size())))];
                    const Place p{kind, (x - art.x - px % art.width) / scale, (y - art.y - px / art.width) / scale};
                    if (!on(p)) continue;
                    if (const float s = cost(p); s < topValue) topValue = s, top = p;
                }
                if (top.kind >= 0) {
                    top = better(top, topValue, cost);
                    if (topValue < v) at = top, v = topValue;
                }
                best[size_t(part)] = at, value[size_t(part)] = v;
            });
            const size_t k = size_t(std::min_element(value.begin(), value.end()) - value.begin());
            // A move costs a little: a dot that would hardly do better stays.
            if (value[k] < oldValue - (oldValue > 0 ? stay * 0.1f : stay) && !(best[k] == old)) layers[i] = best[k], ++moved;
            paint(below, layers[i]);
        }
    }
    return moved;
}

// The main colors of the frames, as player colors: strong colors count more. The colored dots are a bit dark, so the
// colors are lighter, with the same hue.
std::vector<uint32_t> mainColors(const PictureFrames& f, int n) {
    std::vector<std::array<float, 4>> px;
    for (size_t i = 0; i < f.rgba.size(); i += std::max<size_t>(1, f.rgba.size() / 12))
        for (size_t k = 0; k + 3 < f.rgba[i].size(); k += 4 * 5) {
            const uint8_t* s = &f.rgba[i][k];
            if (s[3] < 128) continue;
            const float r = s[0] / 255.0f, g = s[1] / 255.0f, b = s[2] / 255.0f;
            px.push_back({r, g, b, 0.15f + std::max({r, g, b}) - std::min({r, g, b})});
        }
    if (px.empty() || n <= 0) return {};
    const auto far = [](const std::array<float, 4>& a, const std::array<float, 3>& b) { return (a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]); };
    std::vector<std::array<float, 3>> c;
    std::vector<float> d(px.size(), 10.0f);
    while (int(c.size()) < n) {
        size_t at = 0;
        for (size_t i = 0; i < px.size(); ++i)
            if (d[i] * px[i][3] > d[at] * px[at][3]) at = i;
        if (!c.empty() && d[at] < 0.002f) break;  // (the picture has no more colors)
        c.push_back({px[at][0], px[at][1], px[at][2]});
        for (size_t i = 0; i < px.size(); ++i) d[i] = std::min(d[i], far(px[i], c.back()));
    }
    for (int turn = 0; turn < 20; ++turn) {
        std::vector<std::array<double, 4>> sum(c.size(), {0, 0, 0, 0});
        for (const auto& p : px) {
            size_t k = 0;
            for (size_t i = 1; i < c.size(); ++i)
                if (far(p, c[i]) < far(p, c[k])) k = i;
            for (int j = 0; j < 3; ++j) sum[k][size_t(j)] += p[size_t(j)] * p[3];
            sum[k][3] += p[3];
        }
        for (size_t i = 0; i < c.size(); ++i)
            if (sum[i][3] > 0) c[i] = {float(sum[i][0] / sum[i][3]), float(sum[i][1] / sum[i][3]), float(sum[i][2] / sum[i][3])};
    }
    std::vector<uint32_t> out;
    for (const auto& p : c) {
        const float k = 1 / std::max({0.8f, p[0], p[1], p[2]});
        const auto part = [&](float v) { return uint32_t(std::clamp(v * k * 255 + 0.5f, 0.0f, 255.0f)); };
        out.push_back(part(p[0]) << 16 | part(p[1]) << 8 | part(p[2]));
    }
    return out;
}

double frameDistance(const PictureFrames& f, size_t a, size_t b) {
    double s = 0;
    for (size_t i = 0; i < f.rgba[a].size(); i += 4 * 13)
        for (size_t k = 0; k < 4; ++k) {
            const double d = double(f.rgba[a][i + k]) - f.rgba[b][i + k];
            s += d * d;
        }
    return s;
}

// How far a frame's colors are from their mean.
double colorSpread(const PictureFrames& f, size_t frame) {
    double sum[3] = {}, square = 0, n = 0;
    const auto& px = f.rgba[frame];
    for (size_t i = 0; i + 3 < px.size(); i += 4 * 7) {
        if (px[i + 3] < 128) continue;
        for (size_t k = 0; k < 3; ++k) sum[k] += px[i + k], square += double(px[i + k]) * px[i + k];
        ++n;
    }
    return n ? square / n - (sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2]) / (n * n) : 0;
}

// The frames that differ most from each other, the first one first: each scene of an animation gets its dots.
std::vector<size_t> keyFrames(const PictureFrames& f, size_t n) {
    std::vector<size_t> keys{0};
    std::vector<double> d(f.rgba.size(), 1e300);
    while (keys.size() < n) {
        size_t at = 0;
        for (size_t i = 0; i < d.size(); ++i) d[i] = std::min(d[i], frameDistance(f, i, keys.back()));
        for (size_t i = 0; i < d.size(); ++i)
            if (d[i] > d[at]) at = i;
        keys.push_back(at);
    }
    return keys;
}

}  // namespace

bool convertPicture(const PictureKit& kit, const PictureFrames& f, int cycles, const EffectPictureSettings& settings, const std::vector<uint32_t>& given, int freeColors, const PictureProgress& progress,
                    EffectPicture& out, std::string& why) {
    EffectPictureSettings s = settings;
    fixEffectPictureSettings(s);
    out = {};
    if (!kit.loaded()) return why = "the game's files do not have the effects", false;
    if (f.rgba.empty() || f.width <= 0 || f.height <= 0) return why = "there is nothing to see in the picture", false;
    if (s.pixels) return convertPixels(kit.impl(), f, cycles, s.dots, progress, out, why);
    Workers workers;
    Search q{kit.impl(), workers};
    q.planes = s.look == PictureFor::Both ? 2 : 1, q.scale = s.look == PictureFor::Hd ? 2 : 1;
    const int margin = 12, mw = f.width + 2 * margin, mh = f.height + 2 * margin;  // (map pixels)
    q.w = mw * q.scale, q.h = mh * q.scale, q.cx = mw / 2, q.cy = mh / 2;
    if (q.planes == 2) {
        const float b = std::clamp(s.balance, 2, 98) / 100.0f;
        q.gain[0] = std::sqrt(2 * b), q.gain[1] = std::sqrt(2 * (1 - b));
    }
    out.width = f.width, out.height = f.height, out.cycles = std::max(1, cycles);
    std::vector<uint32_t> colors(given.begin(), given.begin() + std::ptrdiff_t(std::min<size_t>(given.size(), kEffectPictureColors)));
    for (const uint32_t c : mainColors(f, std::clamp(freeColors, 0, kEffectPictureColors - int(colors.size()))))
        if (std::find(colors.begin(), colors.end(), c) == colors.end()) colors.push_back(c);
    std::vector<EffectPictureDot> dots = pictureDotList(s.look);
    for (size_t c = 0; c < colors.size(); ++c)
        for (int k = 0; k < kColorDotFrames; ++k)
            for (const int look : {0, 6})
                for (const bool mirrored : {false, true})
                    if (!mirrored || k) dots.push_back({uint16_t(kColorDotImage), uint8_t(k), uint8_t(look), int8_t(c), mirrored});
    q.addKinds(dots, colors);
    if (q.kinds.empty()) return why = "the game's files do not have the effects", false;
    const size_t n = f.rgba.size();
    std::vector<std::array<Target, 2>> targets(n);
    workers.run(int(n), [&](int i) {
        const std::vector<uint8_t> large = q.scale == 2 ? resized(f.rgba[size_t(i)], f.width, f.height, f.width * 2, f.height * 2) : std::vector<uint8_t>{};
        for (int p = 0; p < q.planes; ++p) targets[size_t(i)][size_t(p)] = q.target(q.scale == 2 ? large : f.rgba[size_t(i)], f.width * q.scale, f.height * q.scale, p);
    });
    const auto still = [&](const std::vector<Place>& layers) {  // (for the progress: one frame)
        EffectPicture e;
        e.width = f.width, e.height = f.height, e.cycles = out.cycles, e.colors = colors, e.frames.resize(1);
        for (const auto& l : layers)
            if (l.kind >= 0) e.frames[0].push_back({uint16_t(e.dots.size()), int16_t(l.x - q.cx), int16_t(l.y - q.cy)}), e.dots.push_back(q.kinds[size_t(l.kind)].dot);
        return e;
    };
    // The dots of a still picture, or of an animation's frame `at`.
    bool stop = false;
    float from = 0, share = 1;  // (the part of the progress)
    const auto tell = [&](float done, const std::vector<Place>& layers) {
        if (!stop && progress && !progress(std::min(1.0f, from + share * done), still(layers))) stop = true;
        return !stop;
    };
    const auto solve = [&](size_t at, int count, int passes) {
        std::vector<Place> l = q.stack(targets[at].data(), count, 100 + at, [&](float done, const std::vector<Place>& layers) { return tell(done * 0.4f, layers); });
        for (int turn = 0; turn < passes && !stop; ++turn) q.pass(l, targets[at].data(), false, 0, 24, 50 + 10 * at + uint64_t(turn)), tell(0.4f + 0.6f * (turn + 1) / passes, l);
        std::erase_if(l, [](const Place& p) { return p.kind < 0; });  // (dots that a pass took out)
        return l;
    };
    std::vector<Place> layers;                // the kind of each layer (an animation's dots keep it)
    std::vector<std::vector<Place>> at(n);    // the layers in each frame
    if (n == 1) {
        layers = at[0] = solve(0, s.dots, 6);
        if (stop) return why.clear(), false;
    } else {
        double want = 0;
        for (const auto& p : targets[0][0].want) want += p.r * p.r + p.g * p.g + p.b * p.b;
        float stay = 0;
        const auto follow = [&](std::vector<Place>& l, size_t frame, int turns) {  // the layers move to a frame: its error
            for (int turn = 0; turn < turns; ++turn) q.pass(l, targets[frame].data(), true, stay, turn ? 8 : 16, 4 * frame + uint64_t(turn));
            Search::Canvas c = q.blank();
            for (const auto& p : l) q.paint(c, p);
            float sum = 0;
            for (int p = 0; p < q.planes; ++p) sum += q.meanError(c, targets[frame].data(), p) * q.gain[p];
            return sum;
        };
        // Which dots: those of the frame with the most colors, or a part from each of three frames that differ. The ones
        // that show these frames best. `scenes`: the layers in those frames.
        const std::vector<size_t> keys = keyFrames(f, std::min<size_t>(3, n));
        std::vector<std::vector<Place>> scenes;
        float least = 1e30f;
        size_t rich = 0;
        for (size_t k = 1; k < keys.size(); ++k)
            if (colorSpread(f, keys[k]) > 1.1 * colorSpread(f, keys[rich])) rich = k;
        for (const bool mixed : {false, true}) {
            from = mixed ? 0.2f : 0.0f, share = mixed ? 0.03f : 0.15f;
            std::vector<Place> l;
            if (!mixed) l = solve(keys[rich], s.dots, 1);
            else {
                std::vector<std::pair<float, Place>> all;  // (by the height in their stack)
                for (const size_t k : keys) {
                    const std::vector<Place> part = solve(k, s.dots / int(keys.size()), 0);
                    for (size_t i = 0; i < part.size(); ++i) all.push_back({float(i) / float(part.size()), part[i]});
                    from += 0.03f;
                }
                std::stable_sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
                for (const auto& a : all) l.push_back(a.second);
            }
            float sum = 0;
            std::vector<std::vector<Place>> in;
            for (const size_t k : keys) {
                if (stop) break;
                in.push_back(l), sum += follow(in.back(), k, 2);
            }
            if (stop) return why.clear(), false;
            if (sum < least) least = sum, scenes = std::move(in), layers = std::move(l);
        }
        if (layers.empty()) return why = "there is nothing to see in the picture", false;
        stay = float(0.01 * want / double(layers.size()));
        from = 0.3f, share = 0.7f;
        std::vector<float> sceneError(keys.size(), 1e30f);
        size_t lastScene = 0;
        std::vector<Place> now = scenes[0];
        for (size_t t = 0; t < n; ++t) {
            size_t scene = 0;
            for (size_t k = 1; k < keys.size(); ++k)
                if (frameDistance(f, t, keys[k]) < frameDistance(f, t, keys[scene])) scene = k;
            const float was = follow(now, t, t ? 2 : 1);
            // Another scene, or the dots do not follow: from the frame of `keys` that is most like this one.
            if (t && (scene != lastScene || was > 1.15f * sceneError[scene])) {
                std::vector<Place> other = scenes[scene];
                if (const float e = follow(other, t, 2); e < was * 0.95f) now = std::move(other), sceneError[scene] = std::min(sceneError[scene], e);
            }
            sceneError[scene] = std::min(sceneError[scene], was), lastScene = scene;
            at[t] = now;
            if (!tell(float(t + 1) / float(n), now)) return why.clear(), false;
        }
    }
    // The dots, without the ones that no frame shows.
    std::vector<int> index(layers.size(), -1);
    for (size_t i = 0; i < layers.size(); ++i)
        if (std::any_of(at.begin(), at.end(), [&](const auto& l) { return l[i].kind >= 0; })) index[i] = int(out.dots.size()), out.dots.push_back(q.kinds[size_t(layers[i].kind)].dot);
    const auto change = [&](const std::vector<Place>* a, const std::vector<Place>& b) {
        std::vector<EffectPictureMove> m;
        for (size_t i = 0; i < b.size(); ++i) {
            const Place old = a ? (*a)[i] : Place{};
            if (index[i] < 0 || old == b[i]) continue;
            if (b[i].kind >= 0) m.push_back({uint16_t(index[i]), int16_t(b[i].x - q.cx), int16_t(b[i].y - q.cy)});
            else if (old.kind >= 0) m.push_back({uint16_t(index[i])});
        }
        return m;
    };
    for (size_t t = 0; t < n; ++t) out.frames.push_back(change(t ? &at[t - 1] : nullptr, at[t]));
    if (n > 1) out.frames.push_back(change(&at[n - 1], at[0]));
    // The colors that no dot has go.
    std::vector<int> to(colors.size(), -1);
    for (auto& d : out.dots)
        if (d.color >= 0) {
            int& c = to[size_t(d.color)];
            if (c < 0) c = int(out.colors.size()), out.colors.push_back(colors[size_t(d.color)]);
            d.color = int8_t(c);
        }
    double hd = 0, sd = 0;
    for (size_t t = 0; t < n; ++t) {
        Search::Canvas c = q.blank();
        for (const auto& l : at[t]) q.paint(c, l);
        const float a = q.meanError(c, targets[t].data(), 0);
        if (q.planes == 2) hd += a, sd += q.meanError(c, targets[t].data(), 1);
        else (q.scale == 2 ? hd : sd) += a;
    }
    out.errorHd = float(hd / double(n)), out.errorSd = float(sd / double(n));
    return true;
}

void drawEffectPicture(const PictureKit& kit, const EffectPicture& p, int frame, bool hd, int margin, int& width, int& height, std::vector<uint8_t>& rgba) {
    // (square pixels are the same in both: the small art is enough)
    if (std::any_of(p.dots.begin(), p.dots.end(), [](const auto& d) { return d.image == kPixelImage || d.image == kPixelTexture; })) hd = false;
    const int scale = hd ? 2 : 1;
    width = (p.width + 2 * margin) * scale, height = (p.height + 2 * margin) * scale;
    rgba.assign(size_t(std::max(0, width)) * size_t(std::max(0, height)) * 4, 0);
    if (rgba.empty() || !kit.loaded() || p.frames.empty()) return;
    std::vector<EffectPictureMove> at(p.dots.size());
    const size_t count = p.frames.size() > 1 ? p.frames.size() - 1 : 1;
    for (size_t t = 0; t <= size_t(std::max(0, frame)) % count; ++t)
        for (const auto& m : p.frames[t])
            if (m.dot < at.size()) at[m.dot] = m;
    std::vector<DotPixel> c(size_t(width) * height);
    std::map<std::tuple<int, int, int, int, bool>, DotArt> arts;
    for (size_t i = 0; i < p.dots.size(); ++i) {
        if (at[i].x == EffectPictureMove::kHidden) continue;
        const auto& d = p.dots[i];
        const auto [found, fresh] = arts.try_emplace({d.image, d.frame, d.look, d.color, d.mirrored});
        if (fresh) found->second = kit.impl().art(d, d.color >= 0 && size_t(d.color) < p.colors.size() ? int64_t(p.colors[size_t(d.color)]) : -1, hd ? kDotHd : kDotSd);
        const DotArt& a = found->second;
        const int x0 = (at[i].x + (p.width + 2 * margin) / 2) * scale + a.x, y0 = (at[i].y + (p.height + 2 * margin) / 2) * scale + a.y;
        for (int y = std::max(0, -y0); y < std::min(a.height, height - y0); ++y)
            for (int x = std::max(0, -x0); x < std::min(a.width, width - x0); ++x) {
                const DotPixel& s = a.px[size_t(y) * a.width + x];
                DotPixel& o = c[size_t(y0 + y) * width + x0 + x];
                o.r = o.r * (1 - s.a) + s.r, o.g = o.g * (1 - s.a) + s.g, o.b = o.b * (1 - s.a) + s.b, o.a = o.a * (1 - s.a) + s.a;
            }
    }
    for (size_t i = 0; i < c.size(); ++i) {
        const float a = c[i].a;
        const auto part = [&](float v) { return a > 0 ? uint8_t(std::clamp(v / a * 255 + 0.5f, 0.0f, 255.0f)) : uint8_t(0); };
        rgba[4 * i] = part(c[i].r), rgba[4 * i + 1] = part(c[i].g), rgba[4 * i + 2] = part(c[i].b), rgba[4 * i + 3] = uint8_t(std::clamp(a * 255 + 0.5f, 0.0f, 255.0f));
    }
}

// --- The file --------------------------------------------------------------------------------------------------------------
// "stardraft effect picture 2" (1: before the black edge had fixed sides), then lines: size, colors, dots (image frame look color mirrored), and one line of moves a frame.

std::string EffectPicture::text() const {
    std::string o = "stardraft effect picture 2\n";
    const auto num = [&](long long v) { o += std::to_string(v), o += ' '; };
    o += "size ", num(width), num(height), num(cycles), num(std::lround(errorHd * 10000)), num(std::lround(errorSd * 10000));
    o += "\ncolors ", num((long long)colors.size());
    for (const auto c : colors) num(c);
    o += "\ndots ", num((long long)dots.size());
    for (const auto& d : dots) num(d.image), num(d.frame), num(d.look), num(d.color), num(d.mirrored);
    o += "\nframes ", num((long long)frames.size()), o += "\n";
    for (const auto& f : frames) {
        num((long long)f.size());
        for (const auto& m : f) num(m.dot), num(m.x), num(m.y);
        o += "\n";
    }
    return o;
}

bool EffectPicture::parse(const std::string& s, std::string& why) {
    *this = {};
    EffectPicture p;
    size_t at = 0;
    bool ok = true;
    const auto space = [&] { while (at < s.size() && (s[at] == ' ' || s[at] == '\n' || s[at] == '\r')) ++at; };
    const auto word = [&](const char* w) {
        space();
        const size_t n = std::strlen(w);
        if (s.compare(at, n, w) != 0) ok = false;
        else at += n;
    };
    const auto num = [&](long long lo, long long hi) -> long long {
        space();
        const bool minus = at < s.size() && s[at] == '-';
        if (minus) ++at;
        long long v = 0;
        const size_t start = at;
        while (ok && at < s.size() && s[at] >= '0' && s[at] <= '9' && at - start < 12) v = v * 10 + (s[at++] - '0');
        if (at == start) ok = false;
        if (minus) v = -v;
        if (v < lo || v > hi) ok = false;
        return ok ? v : lo;
    };
    word("stardraft effect picture 2"), word("size");
    p.width = int(num(1, 1000)), p.height = int(num(1, 1000)), p.cycles = int(num(1, 1000)), p.errorHd = num(0, 100000) / 10000.0f, p.errorSd = num(0, 100000) / 10000.0f;
    word("colors");
    for (long long n = num(0, kEffectPictureColors); ok && n-- > 0;) p.colors.push_back(uint32_t(num(0, 0xFFFFFF)));
    word("dots");
    for (long long n = num(0, kEffectPictureDots); ok && n-- > 0;) {
        EffectPictureDot d;
        d.image = uint16_t(num(0, 998)), d.frame = uint8_t(num(0, 254)), d.look = uint8_t(num(0, 103)), d.color = int8_t(num(-1, (long long)p.colors.size() - 1)), d.mirrored = num(0, 1) != 0;
        p.dots.push_back(d);
    }
    word("frames");
    for (long long n = num(0, kEffectPictureFrames + 1); ok && n-- > 0;) {
        p.frames.emplace_back();
        for (long long m = num(0, 2 * kEffectPictureDots); ok && m-- > 0;) {
            EffectPictureMove v;
            v.dot = uint16_t(num(0, (long long)p.dots.size() - 1)), v.x = int16_t(num(-32768, 1000)), v.y = int16_t(num(-32768, 1000));
            p.frames.back().push_back(v);
        }
    }
    if (!ok) return why = "it is not an effect picture", false;
    *this = std::move(p);
    return true;
}

}  // namespace stardraft
