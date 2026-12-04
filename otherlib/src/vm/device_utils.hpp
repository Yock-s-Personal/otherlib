/**
 * \file vm/device_utils.hpp
 **/
#ifndef OTHERLIB_VM_DEVICE_UTILS_HPP
#define OTHERLIB_VM_DEVICE_UTILS_HPP

namespace other {

  struct other_command_device;

  namespace detail {

    /// a program holds a text as one value: its length above this bit, its address below it
    constexpr uint64_t kTextLengthShift = 32;

    /// the text a program's value stands for, as a view of the program's memory. none when it
    ///  is not inside that memory
    opt<std::string_view> read_device_text(other_command_device* device, uint64_t packed);
    uint64_t write_device_bytes(other_command_device* device, uint64_t offset, std::span<const uint8_t> bytes, uint64_t capacity);

  }  // namespace detail
}  // namespace other

#endif  // OTHERLIB_VM_DEVICE_UTILS_HPP