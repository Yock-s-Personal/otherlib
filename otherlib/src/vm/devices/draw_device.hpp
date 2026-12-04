/**
 * \file vm/devices/draw_device.hpp
 **/
#ifndef OTHERLIB_VM_DEVICES_DRAW_DEVICE_HPP
#define OTHERLIB_VM_DEVICES_DRAW_DEVICE_HPP

#include "vm/builtin_command_devices.hpp"
#include "vm/command_device.hpp"

namespace other {

  /// shapes drawn in the scene for one frame (scripting/script_draw.hpp): a row is asked
  ///  again each frame its shape is to be seen. a colour is four numbers, red green blue
  ///  and how solid, each 0 to 1
  class draw_device : public command_device {
   public:
    enum function : uint8_t {
      LINE = 0x00,
      TRIANGLE,
      POINT,
      RAY,
      ARROW,
      BOX,
      ORIENTED_BOX,
      SPHERE,
      FRUSTUM,
      AXES,
      MESH,
      GRID,
      NUM_FUNCTIONS
    };
    ~draw_device() override = default;

    std::string_view device_name() const override { return "draw"; }
    uint8_t device_id() const override { return builtin_command_device_id::OTHER_DEVICE_DRAW; }

    std::span<const function_descriptor> functions() const override;
  };
  static_assert(is_command_device<draw_device>, "draw_device must be a command_device");

}  // namespace other

#endif  // OTHERLIB_VM_DEVICES_DRAW_DEVICE_HPP
