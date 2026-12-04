/**
 * \file vm/devices/input_device.hpp
 **/
#ifndef OTHERLIB_VM_DEVICES_INPUT_DEVICE_HPP
#define OTHERLIB_VM_DEVICES_INPUT_DEVICE_HPP

#include "vm/builtin_command_devices.hpp"
#include "vm/command_device.hpp"

namespace other {

  /// the keys, the pointer, the pads and the actions as a game is given them
  ///  (scripting/game_input.hpp), and which button of the game's UI has the pointer and
  ///  the focus
  class input_device : public command_device {
   public:
    enum function : uint8_t {
      KEY_DOWN = 0x00,
      KEY_PRESSED,
      KEY_RELEASED,
      SHIFT,
      CTRL,
      ALT,
      SUPER,
      TEXT,
      MOUSE_DOWN,
      MOUSE_PRESSED,
      MOUSE_RELEASED,
      MOUSE_POSITION,
      MOUSE_DELTA,
      MOUSE_SCROLL,
      GAMEPAD_COUNT,
      GAMEPAD_CONNECTED,
      GAMEPAD_NAME,
      GAMEPAD_DOWN,
      GAMEPAD_PRESSED,
      GAMEPAD_RELEASED,
      GAMEPAD_AXIS,
      GAMEPAD_STICK,
      DEAD_ZONE,
      SET_DEAD_ZONE,
      HAS_ACTION,
      ACTION_DOWN,
      ACTION_PRESSED,
      ACTION_RELEASED,
      ACTION_VALUE,
      ACTION_VALUE_2D,
      DEFINE_ACTION,
      DEFINE_ACTION_IN,
      BIND_KEY,
      BIND_KEY_AXIS,
      BIND_MOUSE_BUTTON,
      BIND_MOUSE_AXIS,
      BIND_GAMEPAD_BUTTON,
      BIND_GAMEPAD_AXIS,
      PUSH_CONTEXT,
      POP_CONTEXT,
      SWITCH_CONTEXT,
      CONTEXT,
      POINTER_LOCKED,
      SET_POINTER_LOCKED,
      POINTER_HIDDEN,
      SET_POINTER_HIDDEN,
      UI_HOVERED,
      UI_PRESSED,
      UI_FOCUSED,
      SET_UI_FOCUSED,
      NUM_FUNCTIONS
    };
    ~input_device() override = default;

    std::string_view device_name() const override { return "input"; }
    uint8_t device_id() const override { return builtin_command_device_id::OTHER_DEVICE_INPUT; }

    std::span<const function_descriptor> functions() const override;
    std::span<const enum_descriptor> enums() const override;
  };
  static_assert(is_command_device<input_device>, "input_device must be a command_device");

}  // namespace other

#endif  // OTHERLIB_VM_DEVICES_INPUT_DEVICE_HPP
