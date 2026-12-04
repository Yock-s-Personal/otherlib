/**
 * \file vm/devices/physics_device.hpp
 **/
#ifndef OTHERLIB_VM_DEVICES_PHYSICS_DEVICE_HPP
#define OTHERLIB_VM_DEVICES_PHYSICS_DEVICE_HPP

#include "vm/builtin_command_devices.hpp"
#include "vm/command_device.hpp"

namespace other {

  /// the physics of the scene scripts are in (scripting/script_physics.hpp): what a line
  ///  or a shape meets, what a shape is in, gravity, and a body moved. a body's settings
  ///  are its component's fields
  class physics_device : public command_device {
   public:
    enum function : uint8_t {
      MASK = 0x00,
      RAY,
      RAY_ALL,
      RAY_ALL_COUNT,
      RAY_ALL_AT,
      SPHERE_CAST,
      SPHERE_CAST_ALL,
      SPHERE_CAST_ALL_COUNT,
      SPHERE_CAST_ALL_AT,
      BOX_CAST,
      BOX_CAST_ALL,
      BOX_CAST_ALL_COUNT,
      BOX_CAST_ALL_AT,
      CAPSULE_CAST,
      CAPSULE_CAST_ALL,
      CAPSULE_CAST_ALL_COUNT,
      CAPSULE_CAST_ALL_AT,
      OVERLAP_SPHERE,
      OVERLAP_SPHERE_COUNT,
      OVERLAP_SPHERE_AT,
      OVERLAP_BOX,
      OVERLAP_BOX_COUNT,
      OVERLAP_BOX_AT,
      OVERLAP_CAPSULE,
      OVERLAP_CAPSULE_COUNT,
      OVERLAP_CAPSULE_AT,
      OVERLAP_POINT,
      OVERLAP_POINT_COUNT,
      OVERLAP_POINT_AT,
      GRAVITY,
      SET_GRAVITY,
      TELEPORT,
      MOVE_KINEMATIC,
      LINEAR_VELOCITY,
      SET_LINEAR_VELOCITY,
      ANGULAR_VELOCITY,
      SET_ANGULAR_VELOCITY,
      ADD_FORCE,
      ADD_IMPULSE,
      ADD_TORQUE,
      NUM_FUNCTIONS
    };
    ~physics_device() override = default;

    std::string_view device_name() const override { return "physics"; }
    uint8_t device_id() const override { return builtin_command_device_id::OTHER_DEVICE_PHYSICS; }

    std::span<const function_descriptor> functions() const override;
    std::span<const enum_descriptor> enums() const override;
  };
  static_assert(is_command_device<physics_device>, "physics_device must be a command_device");

}  // namespace other

#endif  // OTHERLIB_VM_DEVICES_PHYSICS_DEVICE_HPP
