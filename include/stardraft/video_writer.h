#pragma once

// An MP4 file (H.264, with AAC sound) from pictures: the timeline's Export video. The system's own encoder makes it
// (Media Foundation, on Windows); on the other systems there is none yet (available: false).

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace stardraft {

class VideoWriter {
public:
    struct Format {
        int width = 1920, height = 1080;  // (even)
        int fps = 30;
        int bitsPerSecond = 8'000'000;
        bool sound = false;  // mono, kRate samples a second
    };
    static constexpr int kRate = 44100;

    static bool available();
    // Null: `error` (English), and no file. `file` is a new one. It is written on a thread of its own.
    static std::unique_ptr<VideoWriter> open(const std::filesystem::path& file, const Format& f, std::string& error);
    // Not finished: the thread ends, and the file is not complete (the caller removes it).
    virtual ~VideoWriter() = default;
    // The next picture (4 bytes a pixel, rows without a gap; `bgra`: blue first), and the sound of its time (Format::sound).
    // It waits while a few pictures are waiting. False: the file could not be written (`finish` says why).
    virtual bool add(std::vector<uint8_t> pixels, bool bgra, std::vector<float> sound) = 0;
    virtual bool finish(std::string& error) = 0;
};

}  // namespace stardraft
