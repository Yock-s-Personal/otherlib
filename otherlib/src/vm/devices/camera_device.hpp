/**
 * \file vm/devices/camera_device.hpp
 **/
#ifndef OTHERLIB_VM_DEVICES_CAMERA_DEVICE_HPP
#define OTHERLIB_VM_DEVICES_CAMERA_DEVICE_HPP

#include "vm/builtin_command_devices.hpp"
#include "vm/command_device.hpp"

namespace other {

  /// the camera the scene is seen through and the picture the game is drawn in
  ///  (scripting/script_camera.hpp). the rest of a camera is its component's fields
  class camera_device : public command_device {
   public:
    enum function : uint8_t {
      MAIN = 0x00,
      SET_MAIN,
      VIEW_SIZE,
      SCREEN_RAY,
      SCREEN_RAY_OF,
      WORLD_TO_SCREEN,
      WORLD_TO_SCREEN_OF,
      NUM_FUNCTIONS
    };
    ~camera_device() override = default;

    std::string_view device_name() const override { return "camera"; }
    uint8_t device_id() const override { return builtin_command_device_id::OTHER_DEVICE_CAMERA; }

    std::span<const function_descriptor> functions() const override;
  };
  static_assert(is_command_device<camera_device>, "camera_device must be a command_device");

  /// the window a game has (scripting/script_window.hpp), and the game's end
  class window_device : public command_device {
   public:
    enum function : uint8_t {
      SIZE = 0x00,
      SET_SIZE,
      FULLSCREEN,
      SET_FULLSCREEN,
      TITLE,
      SET_TITLE,
      HAS_KEYBOARD,
      QUIT,
      NUM_FUNCTIONS
    };
    ~window_device() override = default;

    std::string_view device_name() const override { return "window"; }
    uint8_t device_id() const override { return builtin_command_device_id::OTHER_DEVICE_WINDOW; }

    std::span<const function_descriptor> functions() const override;
  };
  static_assert(is_command_device<window_device>, "window_device must be a command_device");

}  // namespace other

#endif  // OTHERLIB_VM_DEVICES_CAMERA_DEVICE_HPP
