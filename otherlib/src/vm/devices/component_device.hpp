/**
 * \file vm/devices/component_device.hpp
 * a field of a component on an object, read and written by the ids the components are
 * described under. what 'door.transform.local_position' in a script is compiled to
 **/
#ifndef OTHERLIB_VM_DEVICES_COMPONENT_DEVICE_HPP
#define OTHERLIB_VM_DEVICES_COMPONENT_DEVICE_HPP

#include "vm/builtin_command_devices.hpp"
#include "vm/command_device.hpp"

namespace other {

  class component_device final : public command_device {
   public:
    /// each takes an object, a component's id and a field's id, and a set the value after
    ///  them. 'int' is every whole number: a yes or no, an enum, an object and an asset too
    enum function : uint8_t {
      GET_INT = 0x00,
      GET_FLOAT = 0x01,
      GET_TEXT = 0x02,
      GET_VEC2 = 0x03,
      GET_VEC3 = 0x04,
      GET_VEC4 = 0x05,
      GET_QUAT = 0x06,
      SET_INT = 0x07,
      SET_FLOAT = 0x08,
      SET_TEXT = 0x09,
      SET_VEC2 = 0x0A,
      SET_VEC3 = 0x0B,
      SET_VEC4 = 0x0C,
      SET_QUAT = 0x0D,
      NUM_FUNCTIONS,
    };

    ~component_device() override = default;

    std::string_view device_name() const override { return "component"; }
    uint8_t device_id() const override { return builtin_command_device_id::OTHER_DEVICE_COMPONENT; }

    std::span<const function_descriptor> functions() const override;
  };
  static_assert(is_command_device<component_device>, "component_device must satisfy is_command_device concept");

}  // namespace other

#endif  // OTHERLIB_VM_DEVICES_COMPONENT_DEVICE_HPP
