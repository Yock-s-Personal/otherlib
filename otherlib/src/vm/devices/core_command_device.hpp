/**
 * \file vm/devices/core_command_device.hpp
 **/
#ifndef OTHERLIB_VM_DEVICES_CORE_COMMAND_DEVICE_HPP
#define OTHERLIB_VM_DEVICES_CORE_COMMAND_DEVICE_HPP

#include "vm/builtin_command_devices.hpp"
#include "vm/command_device.hpp"

namespace other {

  class core_command_device final : public command_device {
   public:
    enum function : uint8_t {
      LOG = 0x00,
      LOG_U64 = 0x01,
      /// the three times are in microseconds: since the epoch when the vm was started, since
      ///  the vm was started, and since the epoch
      INIT_TIME = 0x02,
      TIME_SINCE_INIT = 0x03,
      TIME_SINCE_EPOCH = 0x04,
      RANDOM = 0x05,
      /// the name of one of the vm's status numbers
      ERROR_NAME = 0x06,
      /// the program runs no further until the next frame
      YIELD = 0x07,
      /// what '+' with a text on either side is made of: two texts as one, and a number
      ///  or a yes or no written as a person would write it
      JOIN = 0x08,
      TEXT_OF_INT = 0x09,
      TEXT_OF_FLOAT = 0x0A,
      TEXT_OF_BOOL = 0x0B,
      /// '==' on two texts: whether their letters are the same
      SAME_TEXT = 0x0C,
      NUM_FUNCTIONS,
    };
    ~core_command_device() override = default;

    std::string_view device_name() const override { return "core"; }
    uint8_t device_id() const override { return builtin_command_device_id::OTHER_DEVICE_CORE; }

    std::span<const function_descriptor> functions() const override;
    /// Log: the levels of a line of the log, as 'core log' and 'core log_u64' take them
    std::span<const enum_descriptor> enums() const override;
  };
  static_assert(is_command_device<core_command_device>, "core_command_device must satisfy is_command_device concept");

}  // namespace other

#endif  // OTHERLIB_VM_DEVICES_CORE_COMMAND_DEVICE_HPP