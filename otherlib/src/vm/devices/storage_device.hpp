/**
 * \file vm/devices/storage_device.hpp
 **/
#ifndef OTHERLIB_VM_DEVICES_STORAGE_DEVICE_HPP
#define OTHERLIB_VM_DEVICES_STORAGE_DEVICE_HPP

#include "vm/builtin_command_devices.hpp"
#include "vm/command_device.hpp"

namespace other {

  /// what a game keeps from one run to the next (scripting/script_storage.hpp): named
  ///  stores of named values, and whole files of text beside them
  class storage_device : public command_device {
   public:
    enum function : uint8_t {
      HAS = 0x00,
      GET_INT,
      SET_INT,
      GET_FLOAT,
      SET_FLOAT,
      GET_BOOL,
      SET_BOOL,
      GET_TEXT,
      SET_TEXT,
      GET_VEC2,
      SET_VEC2,
      GET_VEC3,
      SET_VEC3,
      GET_VEC4,
      SET_VEC4,
      REMOVE,
      CLEAR,
      SAVE,
      SAVE_ALL,
      READ_TEXT,
      WRITE_TEXT,
      HAS_FILE,
      DELETE_FILE,
      FOLDER,
      NUM_FUNCTIONS
    };
    ~storage_device() override = default;

    std::string_view device_name() const override { return "storage"; }
    uint8_t device_id() const override { return builtin_command_device_id::OTHER_DEVICE_STORAGE; }

    std::span<const function_descriptor> functions() const override;
  };
  static_assert(is_command_device<storage_device>, "storage_device must be a command_device");

}  // namespace other

#endif  // OTHERLIB_VM_DEVICES_STORAGE_DEVICE_HPP
