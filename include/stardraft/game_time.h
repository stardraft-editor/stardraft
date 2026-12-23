#pragma once

// Game time. At the speed Fastest a frame is 42 ms, so a second is 1000/42 frames: about 23.81, not 24 (24 makes each
// time 0.8% too long, 4.8 s in 10 minutes). Use these for each change between frames and seconds.

#include <cstdint>

namespace stardraft {

inline constexpr int kGameFrameMs = 42;
inline constexpr double kGameFramesPerSecond = 1000.0 / kGameFrameMs;

constexpr double secondsOfFrames(double frames) { return frames * kGameFrameMs / 1000; }
// To the nearest frame.
constexpr uint32_t framesOfSeconds(double seconds) { return uint32_t(seconds * 1000 / kGameFrameMs + 0.5); }

}  // namespace stardraft
