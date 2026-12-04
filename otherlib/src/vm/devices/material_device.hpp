/**
 * \file vm/devices/material_device.hpp
 **/
#ifndef OTHERLIB_VM_DEVICES_MATERIAL_DEVICE_HPP
#define OTHERLIB_VM_DEVICES_MATERIAL_DEVICE_HPP

#include "vm/builtin_command_devices.hpp"
#include "vm/command_device.hpp"

namespace other {

  /// a loaded material's values, read and set by their names. a value set is the
  ///  material's for as long as it is loaded, for every object drawn with it; its file is
  ///  not written
  class material_device : public command_device {
   public:
    enum function : uint8_t {
      OF = 0x00,
      HAS = 0x01,
      NUMBER = 0x02,
      VECTOR = 0x03,
      SET_NUMBER = 0x04,
      SET_VECTOR = 0x05,
      NUM_FUNCTIONS
    };
    ~material_device() override = default;

    std::string_view device_name() const override { return "material"; }
    uint8_t device_id() const override { return builtin_command_device_id::OTHER_DEVICE_MATERIAL; }

    std::span<const function_descriptor> functions() const override;
  };
  static_assert(is_command_device<material_device>, "material_device must be a command_device");

}  // namespace other

#endif  // OTHERLIB_VM_DEVICES_MATERIAL_DEVICE_HPP
