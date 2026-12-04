/**
 * \file vm/devices/math_device.hpp
 **/
#ifndef OTHERLIB_VM_DEVICES_MATH_DEVICE_HPP
#define OTHERLIB_VM_DEVICES_MATH_DEVICE_HPP

#include "vm/builtin_command_devices.hpp"
#include "vm/command_device.hpp"

namespace other {

  /// the maths a program has no operator for: the angle functions and the rest for a
  ///  number, the products and lengths of vectors, turns, and numbers from a seed. angles
  ///  a row takes are radians but where it says degrees, as C#'s Mathf has them
  class math_device : public command_device {
   public:
    enum function : uint8_t {
      SIN = 0x00,
      COS,
      TAN,
      ASIN,
      ACOS,
      ATAN,
      ATAN2,
      RADIANS,
      DEGREES,
      SQRT,
      POW,
      ABS,
      SIGN,
      MIN,
      MAX,
      CLAMP,
      FLOOR,
      CEIL,
      ROUND,
      LERP,
      DOT,
      CROSS,
      LENGTH,
      DISTANCE,
      NORMALIZE,
      LERP_VEC3,
      DOT_VEC2,
      LENGTH_VEC2,
      DISTANCE_VEC2,
      NORMALIZE_VEC2,
      LERP_VEC2,
      QUAT_FROM_EULER,
      EULER_FROM_QUAT,
      ANGLE_AXIS,
      ROTATE,
      SEED,
      RANDOM,
      RANDOM_RANGE,
      RANDOM_INT,
      NUM_FUNCTIONS
    };
    ~math_device() override = default;

    std::string_view device_name() const override { return "math"; }
    uint8_t device_id() const override { return builtin_command_device_id::OTHER_DEVICE_MATH; }

    std::span<const function_descriptor> functions() const override;
  };
  static_assert(is_command_device<math_device>, "math_device must be a command_device");

}  // namespace other

#endif  // OTHERLIB_VM_DEVICES_MATH_DEVICE_HPP
