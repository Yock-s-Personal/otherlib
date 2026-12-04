/**
 * \file vm/devices/object_device.hpp
 **/
#ifndef OTHERLIB_VM_DEVICES_OBJECT_DEVICE_HPP
#define OTHERLIB_VM_DEVICES_OBJECT_DEVICE_HPP

#include "vm/builtin_command_devices.hpp"
#include "vm/command_device.hpp"

namespace other {

  /// an object of the active scene: its name and tags, what it is under and what is under
  ///  it, its switches, its components by name, making and unmaking it, and a message to
  ///  its scripts. finding one by its name is the scene device's; where it is, is the
  ///  transform device's
  class object_device : public command_device {
   public:
    enum function : uint8_t {
      EXISTS = 0x00,
      NAME,
      SET_NAME,
      HAS_TAG,
      ADD_TAG,
      REMOVE_TAG,
      PARENT,
      SET_PARENT,
      UNPARENT,
      CHILDREN,
      CHILD_COUNT,
      CHILD,
      WITH_TAG,
      WITH_TAG_COUNT,
      WITH_TAG_AT,
      ACTIVE,
      SET_ACTIVE,
      ACTIVE_IN_SCENE,
      VISIBLE,
      SET_VISIBLE,
      HAS_COMPONENT,
      ADD_COMPONENT,
      REMOVE_COMPONENT,
      DESTROY,
      INSTANTIATE,
      INSTANTIATE_UNDER,
      DUPLICATE,
      SEND_MESSAGE,
      SEND_MESSAGE_INT,
      SEND_MESSAGE_FLOAT,
      SEND_MESSAGE_BOOL,
      SEND_MESSAGE_TEXT,
      SEND_MESSAGE_VEC2,
      SEND_MESSAGE_VEC3,
      SEND_MESSAGE_VEC4,
      SEND_MESSAGE_QUAT,
      SEND_MESSAGE_OBJECT,
      NUM_FUNCTIONS
    };
    ~object_device() override = default;

    std::string_view device_name() const override { return "object"; }
    uint8_t device_id() const override { return builtin_command_device_id::OTHER_DEVICE_OBJECT; }

    std::span<const function_descriptor> functions() const override;
  };
  static_assert(is_command_device<object_device>, "object_device must be a command_device");

}  // namespace other

#endif  // OTHERLIB_VM_DEVICES_OBJECT_DEVICE_HPP
