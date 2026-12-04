/**
 * \file math/seeded_random.hpp
 *
 * numbers that only look random, and are the same again from the same seed (PCG32). a
 * script's Random in C# is this written again, and a test holds the two together
 **/
#ifndef OTHER_CORE_MATH_SEEDED_RANDOM_HPP
#define OTHER_CORE_MATH_SEEDED_RANDOM_HPP

#include <algorithm>

#include "core/defines.hpp"

namespace other {

  struct seeded_random {
    constexpr static uint64_t kMultiplier = 6364136223846793005ull;
    constexpr static uint64_t kStream = 1442695040888963407ull;

    uint64_t state = 0;

    constexpr explicit seeded_random(const uint64_t from = 0) { seed(from); }

    constexpr void seed(const uint64_t from) {
      state = 0;
      next();
      state += from;
      next();
    }

    constexpr uint32_t next() {
      const uint64_t old = state;
      state = old * kMultiplier + kStream;
      const uint32_t mixed = static_cast<uint32_t>(((old >> 18u) ^ old) >> 27u);
      const uint32_t turn = static_cast<uint32_t>(old >> 59u);
      return (mixed >> turn) | (mixed << ((32u - turn) & 31u));
    }

    /// from 0 up to and not 1, of 24 bits: every one of them is a float exactly
    constexpr float next_float() { return static_cast<float>(next() >> 8u) * (1.f / 16777216.f); }

    constexpr float range(const float min, const float max) { return min + (max - min) * next_float(); }

    /// from min up to and not max. min when nothing is between them; a span of more
    ///  than 32 bits is cut to that
    constexpr int64_t range_int(const int64_t min, const int64_t max) {
      if (max <= min) {
        return min;
      }
      const uint64_t span = std::min<uint64_t>(static_cast<uint64_t>(max) - static_cast<uint64_t>(min), 0xFFFFFFFFull);
      return min + static_cast<int64_t>((static_cast<uint64_t>(next()) * span) >> 32u);
    }
  };

}  // namespace other

#endif  // OTHER_CORE_MATH_SEEDED_RANDOM_HPP
