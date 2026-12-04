/**
 * \file vm/command_device.hpp
 **/
#ifndef OTHERLIB_VM_COMMAND_DEVICE_HPP
#define OTHERLIB_VM_COMMAND_DEVICE_HPP

#include <concepts>

#include "vm/vm_function.hpp"

namespace other {

  struct other_command_device;

  class command_device {
   public:
    virtual ~command_device() = default;

    virtual std::string_view device_name() const = 0;
    virtual uint8_t device_id() const = 0;

    virtual std::span<const function_descriptor> functions() const = 0;
    /// the enums its functions take values of. a name is one enum for every device
    virtual std::span<const enum_descriptor> enums() const { return {}; }

    virtual bool ready() const { return true; }
    /// whether a driver has what the rows ask of it. a program is only ever run by one that
    ///  has; Lua is bound in every driver, and a row called where this is no fails instead
    virtual bool serves(driver*) const { return true; }

    const function_descriptor* find_function(uint8_t function_id) const;
    const function_descriptor* find_function(std::string_view name) const;

    /// a program's call: the row's arguments are read out of its registers, r0 up, the
    ///  result goes to rf and the status to rflag
    void dispatch(uint8_t function_id, other_command_device* device);
    /// any other caller's, which has made the row's arguments itself
    void call(const function_descriptor& row, device_call& call);

    /// how many arguments a row can have: r0 to r7 carry a program's
    constexpr static size_t kMaxArguments = 8;
  };

  template <typename T>
  concept is_command_device =
    std::derived_from<T, command_device> &&
    requires(T t) {
      { T::function::NUM_FUNCTIONS } -> std::convertible_to<uint8_t>;
    };

}  // namespace other

#endif  // OTHERLIB_VM_COMMAND_DEVICE_HPP
