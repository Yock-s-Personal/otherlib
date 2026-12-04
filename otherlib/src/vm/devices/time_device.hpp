/**
 * \file vm/devices/time_device.hpp
 **/
#ifndef OTHERLIB_VM_DEVICES_TIME_DEVICE_HPP
#define OTHERLIB_VM_DEVICES_TIME_DEVICE_HPP

#include "vm/builtin_command_devices.hpp"
#include "vm/command_device.hpp"

namespace other {

  /// the scene's time and the real one (scripting/game_time.hpp). the process's own clock
  ///  is the core device's
  class time_device : public command_device {
   public:
    enum function : uint8_t {
      DELTA = 0x00,
      UNSCALED_DELTA = 0x01,
      FIXED_STEP = 0x02,
      SCENE_TIME = 0x03,
      ELAPSED = 0x04,
      FRAME = 0x05,
      SCALE = 0x06,
      SET_SCALE = 0x07,
      PAUSED = 0x08,
      SET_PAUSED = 0x09,
      NUM_FUNCTIONS
    };
    ~time_device() override = default;

    std::string_view device_name() const override { return "time"; }
    uint8_t device_id() const override { return builtin_command_device_id::OTHER_DEVICE_TIME; }

    std::span<const function_descriptor> functions() const override;
  };
  static_assert(is_command_device<time_device>, "time_device must be a command_device");

}  // namespace other

#endif  // OTHERLIB_VM_DEVICES_TIME_DEVICE_HPP
