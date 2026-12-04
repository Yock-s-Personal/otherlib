/**
 * \file scripting/script_random.cpp
 **/
#include "scripting/script_random.hpp"

#include <chrono>

namespace other {
  namespace script_random {

    /// begun from the clock, so that a game that sets no seed is not the same every run
    seeded_random& shared() {
      static seeded_random generator{ static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count()) };
      return generator;
    }

  }  // namespace script_random
}  // namespace other
