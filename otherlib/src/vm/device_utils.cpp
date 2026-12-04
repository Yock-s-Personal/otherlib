/**
 * \file vm/device_utils.cpp
 **/
#include "vm/device_utils.hpp"

#include "core/logger.hpp"
#include "memory/arena.hpp"

#include "vm/other_device.hpp"
#include "vm/vm.hpp"
#include "vm/vm_error.hpp"

namespace other {
  namespace detail {

    opt<std::string_view> read_device_text(other_command_device* device, const uint64_t packed) {
      OTHER_ASSERT(device != nullptr, "Device cannot be null for reading text");
      OTHER_ASSERT(device->memory != nullptr, "Device memory cannot be null for reading text");

      const uint64_t address = packed & ((uint64_t{ 1 } << kTextLengthShift) - 1);
      uint64_t length = packed >> kTextLengthShift;
      if (address >= other_command_device::kMemorySize || length > other_command_device::kMemorySize - address) {
        CORE_LOG_ERROR("[VM] a text at {:#06x} of length {} is not inside the program's memory", address, length);
        return std::nullopt;
      }

      if (length > other_command_device::kMaxStringLen) {
        CORE_LOG_WARN("[VM] a text of length {} at {:#06x} is cut to the longest a device reads, {}", length, address, other_command_device::kMaxStringLen);
        length = other_command_device::kMaxStringLen;
      }

      /// the address is the program's own; where the program was loaded moves it
      const void* start = device->access_current_program_memory(static_cast<uint16_t>(address));
      const uint64_t absolute = device->globalize_address(static_cast<uint16_t>(address));
      if (start == nullptr || length > other_command_device::kMemorySize - absolute) {
        CORE_LOG_ERROR("[VM] a text at {:#06x} of length {} cannot be read: no program is running, or it runs off the end of memory", address, length);
        return std::nullopt;
      }
      return std::string_view{ static_cast<const char*>(start), static_cast<size_t>(length) };
    }

    uint64_t write_device_bytes(other_command_device* device, uint64_t offset, std::span<const uint8_t> bytes, uint64_t capacity) {
      if (offset + bytes.size() > capacity) {
        CORE_LOG_ERROR("[VM] Attempt to write beyond device buffer capacity: offset {} + size {} > capacity {}", offset, bytes.size(), capacity);
        device->write_flag_register(VM_OUT_OF_MEMORY);
        device->stopped = true;
        vm::add_flag(device, other_command_device::VM_ERROR);
        return offset;  // do not write anything if it exceeds capacity
      }

      device->write_current_program_memory(static_cast<uint16_t>(offset), bytes.data(), bytes.size());
      return offset + bytes.size();
    }

  }  // namespace detail
}  // namespace other