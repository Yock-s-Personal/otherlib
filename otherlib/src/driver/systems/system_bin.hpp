/**
 * \file driver/systems/system_bin.hpp
 **/
#ifndef OTHERLIB_DRIVER_SYSTEMS_SYSTEM_BIN_HPP
#define OTHERLIB_DRIVER_SYSTEMS_SYSTEM_BIN_HPP

#include "core/defines.hpp"

namespace other {

  /// takes a file, or a folder with what is in it, to the system's bin, from which it can
  ///  be had back. false when it could not be, and where the system has no bin: nothing
  ///  is ever deleted outright by this
  bool move_to_system_bin(const filepath& file);

}  // namespace other

#endif  // OTHERLIB_DRIVER_SYSTEMS_SYSTEM_BIN_HPP
