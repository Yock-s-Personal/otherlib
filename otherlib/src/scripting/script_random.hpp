/**
 * \file scripting/script_random.hpp
 **/
#ifndef OTHERLIB_SCRIPTING_SCRIPT_RANDOM_HPP
#define OTHERLIB_SCRIPTING_SCRIPT_RANDOM_HPP

#include "math/seeded_random.hpp"

namespace other {
  namespace script_random {

    /// the one generator Lua's Random.Shared and a program's 'math' rows draw from. C#
    ///  has its own, so that a number costs it no call into the engine. main thread only
    seeded_random& shared();

  }  // namespace script_random
}  // namespace other

#endif  // OTHERLIB_SCRIPTING_SCRIPT_RANDOM_HPP
