/**
 * \file vm/devices/timer_device.hpp
 **/
#ifndef OTHERLIB_VM_DEVICES_TIMER_DEVICE_HPP
#define OTHERLIB_VM_DEVICES_TIMER_DEVICE_HPP

#include "vm/builtin_command_devices.hpp"
#include "vm/command_device.hpp"

namespace other {

  /// a function of the project's program called after some seconds, or every so often
  ///  (scripting/script_waits.hpp). the scene's time is counted, and the real one by the
  ///  rows that say unscaled
  class timer_device : public command_device {
   public:
    enum function : uint8_t {
      AFTER = 0x00,
      EVERY = 0x01,
      AFTER_UNSCALED = 0x02,
      EVERY_UNSCALED = 0x03,
      CANCEL = 0x04,
      NUM_FUNCTIONS
    };
    ~timer_device() override = default;

    std::string_view device_name() const override { return "timer"; }
    uint8_t device_id() const override { return builtin_command_device_id::OTHER_DEVICE_TIMER; }

    std::span<const function_descriptor> functions() const override;
  };
  static_assert(is_command_device<timer_device>, "timer_device must be a command_device");

}  // namespace other

#endif  // OTHERLIB_VM_DEVICES_TIMER_DEVICE_HPP
