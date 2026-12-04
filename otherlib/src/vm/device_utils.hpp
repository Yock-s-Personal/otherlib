/**
 * \file vm/device_utils.hpp
 **/
#ifndef OTHERLIB_VM_DEVICE_UTILS_HPP
#define OTHERLIB_VM_DEVICE_UTILS_HPP

#include "core/value.hpp"

#include "vm/vm_function.hpp"

namespace other {

  struct other_command_device;

  namespace detail {

    /// a program holds a text as one value: its length above this bit, its address below it
    constexpr uint64_t kTextLengthShift = 32;

    /// the text a program's value stands for, as a view of the program's memory. none when it
    ///  is not inside that memory
    opt<std::string_view> read_device_text(other_command_device* device, uint64_t packed);
    uint64_t write_device_bytes(other_command_device* device, uint64_t offset, std::span<const uint8_t> bytes, uint64_t capacity);

    /// a program holds a vector as decimals in fields of 8 bytes, one after the other, and
    ///  hands it over as the address of the first. false when they are not inside its memory
    bool read_device_decimals(other_command_device* device, uint64_t address, std::span<double> values);
    bool write_device_decimals(other_command_device* device, uint64_t address, std::span<const double> values);

    /// copies a text into the memory after the program and gives the one value a program
    ///  holds it as. it holds until the call or the frame's run it was made in ends. none
    ///  when no program is loaded or there is no room left
    opt<uint64_t> keep_device_text(other_command_device* device, std::string_view text);
    /// the same for a vector: the address of the first of its decimals
    opt<uint64_t> keep_device_decimals(other_command_device* device, std::span<const double> values);

    /// what a device was handed, as an event and a message carry it. an object and an
    ///  asset go as their ids; nothing for a list and for a struct
    value device_value_as_value(const device_value& given);

  }  // namespace detail
}  // namespace other

#endif  // OTHERLIB_VM_DEVICE_UTILS_HPP