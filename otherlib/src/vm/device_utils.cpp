/**
 * \file vm/device_utils.cpp
 **/
#include "vm/device_utils.hpp"

#include <string>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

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

    namespace {

      /// whether a run of bytes at a program's own address is inside the memory it runs in
      bool inside_program(const other_command_device* device, const uint64_t address, const uint64_t length) {
        if ((device->current_program_metadata.state & other_command_device::PROGRAM_STOPPED) != 0) {
          return false;
        }
        const uint64_t room = other_command_device::kMemorySize - device->current_program_metadata.load_address;
        return address <= room && length <= room - address;
      }

    }  // namespace

    bool read_device_decimals(other_command_device* device, const uint64_t address, const std::span<double> values) {
      OTHER_ASSERT(device != nullptr && device->memory != nullptr, "Device and its memory cannot be null for reading decimals");
      if (!inside_program(device, address, values.size_bytes())) {
        CORE_LOG_ERROR("[VM] {} decimals at {:#06x} are not inside the program's memory", values.size(), address);
        return false;
      }
      std::memcpy(values.data(), device->access_current_program_memory(static_cast<uint16_t>(address)), values.size_bytes());
      return true;
    }

    bool write_device_decimals(other_command_device* device, const uint64_t address, const std::span<const double> values) {
      OTHER_ASSERT(device != nullptr && device->memory != nullptr, "Device and its memory cannot be null for writing decimals");
      if (!inside_program(device, address, values.size_bytes())) {
        CORE_LOG_ERROR("[VM] {} decimals cannot be written at {:#06x}: it is not inside the program's memory", values.size(), address);
        return false;
      }
      device->write_current_program_memory(static_cast<uint16_t>(address), reinterpret_cast<const uint8_t*>(values.data()), values.size_bytes());
      return true;
    }

    namespace {

      /// bytes of the memory after the program, as an address of the program's own
      opt<uint16_t> take_scratch(other_command_device* device, const size_t length) {
        OTHER_ASSERT(device != nullptr && device->memory != nullptr, "Device and its memory cannot be null for keeping a value");
        if ((device->current_program_metadata.state & other_command_device::PROGRAM_STOPPED) != 0) {
          return std::nullopt;
        }
        const size_t start = size_t{ device->program_load_cursor } + device->scratch_used;
        if (start + length > other_command_device::kMemorySize) {
          CORE_LOG_ERROR("[VM] no room is left after the program for {} more bytes of what it makes as it runs: {} of {} are taken", length, device->scratch_used,
                         other_command_device::kMemorySize - device->program_load_cursor);
          return std::nullopt;
        }
        device->scratch_used = static_cast<uint16_t>(device->scratch_used + length);
        return static_cast<uint16_t>(start - device->current_program_metadata.load_address);
      }

    }  // namespace

    opt<uint64_t> keep_device_text(other_command_device* device, const std::string_view text) {
      const opt<uint16_t> address = take_scratch(device, text.size());
      if (!address.has_value()) {
        return std::nullopt;
      }
      device->write_current_program_memory(*address, reinterpret_cast<const uint8_t*>(text.data()), text.size());
      return (uint64_t{ text.size() } << kTextLengthShift) | *address;
    }

    opt<uint64_t> keep_device_decimals(other_command_device* device, const std::span<const double> values) {
      const opt<uint16_t> address = take_scratch(device, values.size_bytes());
      if (!address.has_value()) {
        return std::nullopt;
      }
      device->write_current_program_memory(*address, reinterpret_cast<const uint8_t*>(values.data()), values.size_bytes());
      return uint64_t{ *address };
    }

    value device_value_as_value(const device_value& given) {
      const float* parts = given.components;
      switch (given.kind) {
        case device_value_kind::INTEGER: return value{ given.integer };
        case device_value_kind::DECIMAL: return value{ given.decimal };
        case device_value_kind::BOOLEAN: return value{ given.integer != 0 };
        case device_value_kind::TEXT: return value{ std::string{ given.text } };
        case device_value_kind::VEC2: return value{ glm::vec2{ parts[0], parts[1] } };
        case device_value_kind::VEC3: return value{ glm::vec3{ parts[0], parts[1], parts[2] } };
        case device_value_kind::VEC4: return value{ glm::vec4{ parts[0], parts[1], parts[2], parts[3] } };
        case device_value_kind::QUAT: return value{ glm::quat{ parts[3], parts[0], parts[1], parts[2] } };
        case device_value_kind::OBJECT:
        case device_value_kind::ASSET: return value{ static_cast<uint64_t>(given.integer) };
        default: return {};
      }
    }

  }  // namespace detail
}  // namespace other