/**
 * \file vm/builtin_command_devices.hpp
 **/
#ifndef OTHERLIB_VM_BUILTIN_COMMAND_DEVICES_HPP
#define OTHERLIB_VM_BUILTIN_COMMAND_DEVICES_HPP

namespace other {

  class command_bus;

  enum builtin_command_device_id : uint8_t {
    OTHER_DEVICE_CORE = 0x00,
    OTHER_DEVICE_EVENT = 0x01,
    OTHER_DEVICE_ASSET = 0x02,
    OTHER_DEVICE_SCENE = 0x03,
    OTHER_DEVICE_PROJECT = 0x04,
    OTHER_DEVICE_COMPONENT = 0x05,
    OTHER_DEVICE_TIME = 0x06,
    OTHER_DEVICE_INPUT = 0x07,
    OTHER_DEVICE_OBJECT = 0x08,
    OTHER_DEVICE_TRANSFORM = 0x09,
    OTHER_DEVICE_PHYSICS = 0x0A,
    OTHER_DEVICE_AUDIO = 0x0B,
    OTHER_DEVICE_ANIMATION = 0x0C,
    OTHER_DEVICE_CAMERA = 0x0D,
    OTHER_DEVICE_WINDOW = 0x0E,
    OTHER_DEVICE_STORAGE = 0x0F,
    OTHER_DEVICE_MATH = 0x10,
    OTHER_DEVICE_MATERIAL = 0x11,
    OTHER_DEVICE_DRAW = 0x12,
    OTHER_DEVICE_TIMER = 0x13,

    /// constant to mark beginning of user devices
    OTHER_DEVICE_USER_RANGE_START = 0x80,
  };

  /// the devices every driver has. anything that links a program outside a driver registers
  ///  the same set, or the syscall ids it bakes in will not match the driver that loads it
  void register_builtin_command_devices(command_bus& bus);

}  // namespace other

#endif  // OTHERLIB_VM_BUILTIN_COMMAND_DEVICES_HPP