#include "stardraft/video_writer.h"

#ifdef _WIN32

#include <algorithm>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

namespace stardraft {

namespace {

using Microsoft::WRL::ComPtr;

// Media Foundation's functions, looked up when they are needed: Windows N has none of them, and the program must start there.
struct Mf {
    HMODULE plat = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    HMODULE rw = LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    template <class F>
    static F get(HMODULE m, const char* name) {
        return m ? reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(m, name))) : nullptr;
    }
    decltype(&MFStartup) startup = get<decltype(&MFStartup)>(plat, "MFStartup");
    decltype(&MFShutdown) shutdown = get<decltype(&MFShutdown)>(plat, "MFShutdown");
    decltype(&MFCreateMediaType) mediaType = get<decltype(&MFCreateMediaType)>(plat, "MFCreateMediaType");
    decltype(&MFCreateSample) sample = get<decltype(&MFCreateSample)>(plat, "MFCreateSample");
    decltype(&MFCreateMemoryBuffer) buffer = get<decltype(&MFCreateMemoryBuffer)>(plat, "MFCreateMemoryBuffer");
    decltype(&MFCreateSinkWriterFromURL) sink = get<decltype(&MFCreateSinkWriterFromURL)>(rw, "MFCreateSinkWriterFromURL");
    bool ok() const { return startup && shutdown && mediaType && sample && buffer && sink; }
};
const Mf& mf() {
    static const Mf m;
    return m;
}

constexpr const char* kNoEncoder = "Windows has no H.264 video encoder here (Windows N needs the Media Feature Pack)";
constexpr const char* kNoWrite = "The file cannot be written";

UINT64 pair64(UINT32 a, UINT32 b) { return UINT64(a) << 32 | b; }

// The picture as the encoder takes it: NV12, BT.709, limited range.
void toNv12(const uint8_t* p, bool bgra, int w, int h, uint8_t* out) {
    const int ri = bgra ? 2 : 0, bi = bgra ? 0 : 2;
    uint8_t* uv = out + size_t(w) * size_t(h);
    for (int y = 0; y < h; ++y) {
        const uint8_t* s = p + size_t(y) * size_t(w) * 4;
        uint8_t* d = out + size_t(y) * size_t(w);
        for (int x = 0; x < w; ++x, s += 4) d[x] = uint8_t((47 * s[ri] + 157 * s[1] + 16 * s[bi] + 4224) >> 8);
    }
    for (int y = 0; y + 1 < h; y += 2) {
        const uint8_t* a = p + size_t(y) * size_t(w) * 4;
        const uint8_t* b = a + size_t(w) * 4;
        for (int x = 0; x + 1 < w; x += 2, a += 8, b += 8) {
            const int r = a[ri] + a[ri + 4] + b[ri] + b[ri + 4], g = a[1] + a[5] + b[1] + b[5], l = a[bi] + a[bi + 4] + b[bi] + b[bi + 4];
            *uv++ = uint8_t(std::clamp((-26 * r - 86 * g + 112 * l + 131584) >> 10, 0, 255));
            *uv++ = uint8_t(std::clamp((112 * r - 102 * g - 10 * l + 131584) >> 10, 0, 255));
        }
    }
}

class MfVideoWriter final : public VideoWriter {
public:
    MfVideoWriter(std::filesystem::path file, const Format& f) : file_(std::move(file)), f_(f), thread_([this] { run(); }) {}
    ~MfVideoWriter() override { end(false); }

    bool started(std::string& error) {
        std::unique_lock<std::mutex> lock(m_);
        cv_.wait(lock, [&] { return ready_ || !error_.empty(); });
        error = error_;
        return error_.empty();
    }
    bool add(std::vector<uint8_t> pixels, bool bgra, std::vector<float> sound) override {
        if (pixels.size() != size_t(f_.width) * size_t(f_.height) * 4) return false;
        std::unique_lock<std::mutex> lock(m_);
        cv_.wait(lock, [&] { return frames_.size() < 4 || !error_.empty(); });
        if (!error_.empty()) return false;
        frames_.push_back({std::move(pixels), std::move(sound), bgra});
        cv_.notify_all();
        return true;
    }
    bool finish(std::string& error) override {
        end(true);
        error = error_;
        return error_.empty();
    }

private:
    struct Frame {
        std::vector<uint8_t> pixels;
        std::vector<float> sound;
        bool bgra;
    };
    void end(bool whole) {
        {
            std::lock_guard<std::mutex> lock(m_);
            if (!done_) done_ = true, whole_ = whole;
        }
        cv_.notify_all();
        if (thread_.joinable()) thread_.join();
    }
    void fail(const char* why) {
        std::lock_guard<std::mutex> lock(m_);
        if (error_.empty()) error_ = why;
        cv_.notify_all();
    }

    void run() {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (!mf().ok() || FAILED(mf().startup(MF_VERSION, MFSTARTUP_LITE))) {
            fail(kNoEncoder);
        } else {
            write();
            sink_.Reset();
            mf().shutdown();
        }
        if (SUCCEEDED(com)) CoUninitialize();
    }
    bool begin() {
        if (FAILED(mf().sink(file_.c_str(), nullptr, nullptr, &sink_))) return fail(kNoWrite), false;
        ComPtr<IMFMediaType> out, in;
        if (FAILED(mf().mediaType(&out)) || FAILED(mf().mediaType(&in))) return fail(kNoEncoder), false;
        for (IMFMediaType* t : {out.Get(), in.Get()}) {
            t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
            t->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
            t->SetUINT64(MF_MT_FRAME_SIZE, pair64(UINT32(f_.width), UINT32(f_.height)));
            t->SetUINT64(MF_MT_FRAME_RATE, pair64(UINT32(f_.fps), 1));
            t->SetUINT64(MF_MT_PIXEL_ASPECT_RATIO, pair64(1, 1));
            t->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
            t->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709);
            t->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709);
            t->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
        }
        out->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264), out->SetUINT32(MF_MT_AVG_BITRATE, UINT32(f_.bitsPerSecond));
        out->SetUINT32(MF_MT_MPEG2_PROFILE, 100);  // (High)
        in->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
        if (FAILED(sink_->AddStream(out.Get(), &video_)) || FAILED(sink_->SetInputMediaType(video_, in.Get(), nullptr))) return fail(kNoEncoder), false;
        if (f_.sound) {
            ComPtr<IMFMediaType> aac, pcm;
            if (FAILED(mf().mediaType(&aac)) || FAILED(mf().mediaType(&pcm))) return fail(kNoEncoder), false;
            for (IMFMediaType* t : {aac.Get(), pcm.Get()}) {
                t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
                t->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
                t->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, UINT32(kRate));
                t->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
            }
            aac->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC), aac->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 16000);
            pcm->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
            pcm->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4), pcm->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, UINT32(kRate) * 4);
            if (FAILED(sink_->AddStream(aac.Get(), &audio_)) || FAILED(sink_->SetInputMediaType(audio_, pcm.Get(), nullptr))) return fail(kNoEncoder), false;
        }
        if (FAILED(sink_->BeginWriting())) return fail(kNoEncoder), false;
        return true;
    }
    template <class Fill>
    bool sample(DWORD stream, size_t bytes, LONGLONG at, LONGLONG length, Fill fill) {
        ComPtr<IMFMediaBuffer> b;
        ComPtr<IMFSample> s;
        BYTE* p = nullptr;
        if (FAILED(mf().buffer(DWORD(bytes), &b)) || FAILED(b->Lock(&p, nullptr, nullptr))) return false;
        fill(p);
        b->Unlock(), b->SetCurrentLength(DWORD(bytes));
        return SUCCEEDED(mf().sample(&s)) && SUCCEEDED(s->AddBuffer(b.Get())) && SUCCEEDED(s->SetSampleTime(at)) &&
               SUCCEEDED(s->SetSampleDuration(length)) && SUCCEEDED(sink_->WriteSample(stream, s.Get()));
    }
    void write() {
        if (!begin()) return;
        {
            std::lock_guard<std::mutex> lock(m_);
            ready_ = true;
        }
        cv_.notify_all();
        constexpr LONGLONG kSecond = 10'000'000;
        LONGLONG n = 0, samples = 0;
        for (;; ++n) {
            Frame f;
            {
                std::unique_lock<std::mutex> lock(m_);
                cv_.wait(lock, [&] { return !frames_.empty() || done_; });
                if (done_ && !whole_) return;
                if (frames_.empty()) break;
                f = std::move(frames_.front());
                frames_.pop_front();
            }
            cv_.notify_all();
            const LONGLONG at = n * kSecond / f_.fps, next = (n + 1) * kSecond / f_.fps;
            if (!sample(video_, size_t(f_.width) * size_t(f_.height) * 3 / 2, at, next - at,
                        [&](BYTE* p) { toNv12(f.pixels.data(), f.bgra, f_.width, f_.height, p); }))
                return fail(kNoWrite);
            if (!f_.sound || f.sound.empty()) continue;
            const LONGLONG a0 = samples * kSecond / kRate, a1 = (samples + LONGLONG(f.sound.size())) * kSecond / kRate;
            samples += LONGLONG(f.sound.size());
            if (!sample(audio_, f.sound.size() * 4, a0, a1 - a0, [&](BYTE* p) {
                    for (float v : f.sound) {
                        const int16_t s = int16_t(std::clamp(v, -1.0f, 1.0f) * 32767);
                        std::memcpy(p, &s, 2), std::memcpy(p + 2, &s, 2);
                        p += 4;
                    }
                }))
                return fail(kNoWrite);
        }
        if (!n || FAILED(sink_->Finalize())) fail(kNoWrite);
    }

    std::filesystem::path file_;
    Format f_;
    ComPtr<IMFSinkWriter> sink_;  // (the thread's)
    DWORD video_ = 0, audio_ = 0;
    std::mutex m_;
    std::condition_variable cv_;
    std::deque<Frame> frames_;
    std::string error_;
    bool ready_ = false, done_ = false, whole_ = false;
    std::thread thread_;  // (the last: it uses the others)
};

}  // namespace

bool VideoWriter::available() { return mf().ok(); }

std::unique_ptr<VideoWriter> VideoWriter::open(const std::filesystem::path& file, const Format& f, std::string& error) {
    if (f.width <= 0 || f.height <= 0 || f.width % 2 || f.height % 2 || f.fps <= 0) return error = "The size of the video is not possible", nullptr;
    auto w = std::make_unique<MfVideoWriter>(file, f);
    if (!w->started(error)) {
        w.reset();
        std::error_code ec;
        std::filesystem::remove(file, ec);
        return nullptr;
    }
    return w;
}

}  // namespace stardraft

#else

namespace stardraft {

bool VideoWriter::available() { return false; }
std::unique_ptr<VideoWriter> VideoWriter::open(const std::filesystem::path&, const Format&, std::string& error) {
    return error = "This system has no video encoder", nullptr;
}

}  // namespace stardraft

#endif
