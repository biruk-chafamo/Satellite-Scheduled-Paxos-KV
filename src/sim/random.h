#pragma once

#include <cstdint>
#include <random>

namespace orbitkv {

// Used in place of the <random> distributions, whose output differs between standard
// libraries. These give the same values on every platform.

// Inclusive on both ends.
inline std::int64_t uniformInt(std::mt19937_64& rng, std::int64_t lo, std::int64_t hi) {
  if (hi <= lo) return lo;
  const auto span = static_cast<std::uint64_t>(hi - lo) + 1;
  return lo + static_cast<std::int64_t>(rng() % span);
}

inline bool chance(std::mt19937_64& rng, double probability) {
  if (probability <= 0) return false;
  // The top 53 bits as a double in [0, 1).
  return static_cast<double>(rng() >> 11) * 0x1.0p-53 < probability;
}

}  // namespace orbitkv
