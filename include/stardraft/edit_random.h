#pragma once

// The random numbers of the map's edits. Each random edit takes a seed (Editor::nextSeed), and the same seed gives the
// same result on every system: std::shuffle and the std distributions are not the same in each standard library, so the
// edits use these with std::mt19937 (which is).

#include <cstddef>
#include <cstdint>
#include <random>
#include <utility>
#include <vector>

namespace stardraft {

// A well spread number from two (splitmix64's finish): a map's seed and the number of a draw.
inline uint64_t mixSeed(uint64_t seed, uint64_t n) {
    uint64_t z = seed + (n + 1) * 0x9E3779B97F4A7C15ull;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

template <class T>
void seededShuffle(std::vector<T>& v, std::mt19937& rng) {
    for (size_t i = v.size(); i > 1; --i) std::swap(v[i - 1], v[size_t(rng()) % i]);
}

// From lo to hi (hi itself is not given).
inline double seededReal(std::mt19937& rng, double lo, double hi) { return lo + (hi - lo) * (double(rng()) / 4294967296.0); }

}  // namespace stardraft
