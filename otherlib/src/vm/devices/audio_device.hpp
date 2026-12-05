/**
 * \file vm/devices/audio_device.hpp
 **/
#ifndef OTHERLIB_VM_DEVICES_AUDIO_DEVICE_HPP
#define OTHERLIB_VM_DEVICES_AUDIO_DEVICE_HPP

#include "vm/builtin_command_devices.hpp"
#include "vm/command_device.hpp"

namespace other {

  /// the sound of the scene scripts are in (scripting/script_audio.hpp): an object's
  ///  source begun, held and moved in its clip, a sound played once, and the buses. the
  ///  rest of a source is its component's fields
  class audio_device : public command_device {
   public:
    enum function : uint8_t {
      PLAY = 0x00,
      STOP,
      PAUSE,
      RESUME,
      PLAYING,
      PAUSED,
      TIME,
      SET_TIME,
      LENGTH,
      STOP_ALL,
      PLAY_ONE_SHOT,
      BUS_VOLUME,
      SET_BUS_VOLUME,
      BUS_IGNORES_TIME_SCALE,
      SET_BUS_IGNORES_TIME_SCALE,
      NUM_FUNCTIONS
    };
    ~audio_device() override = default;

    std::string_view device_name() const override { return "audio"; }
    uint8_t device_id() const override { return builtin_command_device_id::OTHER_DEVICE_AUDIO; }

    std::span<const function_descriptor> functions() const override;
  };
  static_assert(is_command_device<audio_device>, "audio_device must be a command_device");

  /// an object's animation (scripting/script_audio.hpp): a clip played from its start,
  ///  stopped where it is, and how long it is, and what is asked of its graph: its
  ///  parameters, its state, and a state gone to. the rest is its component's fields
  class animation_device : public command_device {
   public:
    enum function : uint8_t {
      PLAY = 0x00,
      STOP,
      PLAYING,
      TIME,
      SET_TIME,
      LENGTH,
      SET_NUMBER,
      NUMBER,
      SET_FLAG,
      FLAG,
      TRIGGER,
      STATE,
      STATE_PROGRESS,
      IN_TRANSITION,
      GO_TO,
      NUM_FUNCTIONS
    };
    ~animation_device() override = default;

    std::string_view device_name() const override { return "animation"; }
    uint8_t device_id() const override { return builtin_command_device_id::OTHER_DEVICE_ANIMATION; }

    std::span<const function_descriptor> functions() const override;
  };
  static_assert(is_command_device<animation_device>, "animation_device must be a command_device");

}  // namespace other

#endif  // OTHERLIB_VM_DEVICES_AUDIO_DEVICE_HPP
