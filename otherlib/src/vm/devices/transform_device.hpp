/**
 * \file vm/devices/transform_device.hpp
 **/
#ifndef OTHERLIB_VM_DEVICES_TRANSFORM_DEVICE_HPP
#define OTHERLIB_VM_DEVICES_TRANSFORM_DEVICE_HPP

#include "vm/builtin_command_devices.hpp"
#include "vm/command_device.hpp"

namespace other {

  /// where an object is in the world (scene/object_transforms.hpp). its place under its
  ///  parent is its transform component's fields
  class transform_device : public command_device {
   public:
    enum function : uint8_t {
      WORLD_POSITION = 0x00,
      SET_WORLD_POSITION,
      WORLD_ROTATION,
      SET_WORLD_ROTATION,
      WORLD_SCALE,
      FORWARD,
      RIGHT,
      UP,
      POINT_TO_WORLD,
      POINT_TO_LOCAL,
      DIRECTION_TO_WORLD,
      DIRECTION_TO_LOCAL,
      LOOK_AT,
      LOOK_AT_WITH_UP,
      MOVE,
      TURN,
      NUM_FUNCTIONS
    };
    ~transform_device() override = default;

    std::string_view device_name() const override { return "transform"; }
    uint8_t device_id() const override { return builtin_command_device_id::OTHER_DEVICE_TRANSFORM; }

    std::span<const function_descriptor> functions() const override;
  };
  static_assert(is_command_device<transform_device>, "transform_device must be a command_device");

}  // namespace other

#endif  // OTHERLIB_VM_DEVICES_TRANSFORM_DEVICE_HPP
