/**
 * \file vm/command_device.cpp
 **/
#include "vm/command_device.hpp"

#include <array>
#include <bit>

#include "core/logger.hpp"
#include "core/profiler.hpp"

#include "vm/device_utils.hpp"
#include "vm/other_device.hpp"

namespace other {
  namespace {

    /// false for what a program cannot hand over: a text or a vector that is not inside its
    ///  memory, or a kind it has no way to make
    bool read_argument(other_command_device* device, const uint8_t reg, const value_descriptor& param, device_value& value) {
      const uint64_t bits = device->read_register_as_u64(reg);
      value.kind = param.kind;
      switch (param.kind) {
        case device_value_kind::INTEGER:
        case device_value_kind::OBJECT:
        case device_value_kind::ASSET: value.integer = static_cast<int64_t>(bits); break;
        case device_value_kind::BOOLEAN: value.integer = bits != 0 ? 1 : 0; break;
        case device_value_kind::DECIMAL: value.decimal = std::bit_cast<double>(bits); break;
        case device_value_kind::TEXT: {
          const opt<std::string_view> text = detail::read_device_text(device, bits);
          if (!text.has_value()) {
            return false;
          }
          value.text = *text;
        } break;

        case device_value_kind::VEC2:
        case device_value_kind::VEC3:
        case device_value_kind::VEC4:
        case device_value_kind::QUAT: {
          std::array<double, 4> parts = {};
          const size_t count = device_value_parts(param.kind);
          if (!detail::read_device_decimals(device, bits, { parts.data(), count })) {
            return false;
          }
          for (size_t i = 0; i < count; ++i) {
            value.components[i] = static_cast<float>(parts[i]);
          }
        } break;

        default: return false;
      }
      return true;
    }

  }  // namespace

  std::string_view device_value_kind_name(const device_value_kind kind) {
    switch (kind) {
      case device_value_kind::NOTHING: return "nothing";
      case device_value_kind::INTEGER: return "whole number";
      case device_value_kind::DECIMAL: return "number";
      case device_value_kind::BOOLEAN: return "yes or no";
      case device_value_kind::TEXT: return "text";
      case device_value_kind::VEC2: return "vec2";
      case device_value_kind::VEC3: return "vec3";
      case device_value_kind::VEC4: return "vec4";
      case device_value_kind::QUAT: return "quaternion";
      case device_value_kind::OBJECT: return "object";
      case device_value_kind::ASSET: return "asset";
      case device_value_kind::OBJECT_LIST: return "list of objects";
      case device_value_kind::STRUCT: return "struct";
      case device_value_kind::STRUCT_LIST: return "list of structs";
      default: return "unknown";
    }
  }

  const function_descriptor* command_device::find_function(const uint8_t function_id) const {
    for (const function_descriptor& row : functions()) {
      if (row.id == function_id) {
        return &row;
      }
    }
    return nullptr;
  }

  const function_descriptor* command_device::find_function(const std::string_view name) const {
    for (const function_descriptor& row : functions()) {
      if (row.name == name) {
        return &row;
      }
    }
    return nullptr;
  }

  void command_device::dispatch(const uint8_t function_id, other_command_device* device) {
    OTHER_ASSERT(device != nullptr, "Device cannot be null for dispatch");
    PROFILE_SECTION("command_device::dispatch");

    const function_descriptor* row = find_function(function_id);
    if (row == nullptr || row->run == nullptr) {
      CORE_LOG_ERROR("[VM] device '{}' has no function {:#04x}", device_name(), function_id);
      device->write_flag_register(VM_BAD_FUNCTION);
      return;
    }
    OTHER_ASSERT(row->params.size() <= kMaxArguments, "'{}.{}' has {} parameters; a row can have {}", device_name(), row->name, row->params.size(), kMaxArguments);

    std::array<device_value, kMaxArguments> values;
    for (size_t p = 0; p < row->params.size(); ++p) {
      if (!read_argument(device, static_cast<uint8_t>(p), row->params[p], values[p])) {
        CORE_LOG_ERROR("[VM] '{}.{}' was not given a {} as its {}", device_name(), row->name, device_value_kind_name(row->params[p].kind), row->params[p].name);
        const bool by_address = row->params[p].kind == device_value_kind::TEXT || device_value_parts(row->params[p].kind) != 0;
        device->write_flag_register(by_address ? VM_INVALID_MEMORY_ACCESS : VM_BAD_ARGUMENT);
        device->write_return_register(0);
        return;
      }
    }
    /// a vector is given back into the caller's own fields: it says where before it calls
    const size_t parts_given = device_value_parts(row->returns.kind);
    const uint64_t given_at = device->read_return_register();

    device_call call{
      .host = device->host_driver,
      .program = device,
      .arguments = { values.data(), row->params.size() },
    };
    row->run(*this, call);

    if (row->returns.kind == device_value_kind::STRUCT) {
      /// into the caller's own fields as a vector is, a place for each value and for each
      ///  number of a vector. a row that gave none leaves them as they were
      OTHER_ASSERT(row->returns.shape != nullptr, "'{}.{}' gives a struct and does not say which", device_name(), row->name);
      const std::span<const value_descriptor> described = row->returns.shape->fields;
      if (call.fields.has_value() && call.fields->size() == described.size()) {
        ostd::vector<double> places;
        places.reserve(row->returns.shape->places());
        for (size_t f = 0; f < described.size(); ++f) {
          const device_value& given = (*call.fields)[f];
          if (const size_t parts = device_value_parts(described[f].kind); parts != 0) {
            for (size_t i = 0; i < parts; ++i) {
              places.push_back(static_cast<double>(given.components[i]));
            }
          } else if (described[f].kind == device_value_kind::DECIMAL) {
            places.push_back(given.decimal);
          } else {
            places.push_back(std::bit_cast<double>(given.integer));
          }
        }
        if (!detail::write_device_decimals(device, given_at, places)) {
          CORE_LOG_ERROR("[VM] '{}.{}' gives back a {}, and the return register did not say where to put it", device_name(), row->name, row->returns.shape->name);
          device->write_flag_register(VM_INVALID_MEMORY_ACCESS);
          return;
        }
      }
    } else if (parts_given != 0) {
      std::array<double, 4> parts = {};
      for (size_t i = 0; i < parts_given; ++i) {
        parts[i] = static_cast<double>(call.result.components[i]);
      }
      if (!detail::write_device_decimals(device, given_at, { parts.data(), parts_given })) {
        CORE_LOG_ERROR("[VM] '{}.{}' gives back a {}, and the return register did not say where to put it", device_name(), row->name, device_value_kind_name(row->returns.kind));
        device->write_flag_register(VM_INVALID_MEMORY_ACCESS);
        return;
      }
    } else if (row->returns.kind == device_value_kind::TEXT) {
      /// kept after the program, where it holds until the call or the frame's run ends
      const opt<uint64_t> kept = detail::keep_device_text(device, call.result.text);
      device->write_return_register(kept.value_or(0));
      if (!kept.has_value()) {
        CORE_LOG_ERROR("[VM] '{}.{}' gives back a text of {} letters, and the program has nowhere left to keep it", device_name(), row->name, call.result.text.size());
        device->write_flag_register(VM_OUT_OF_MEMORY);
        return;
      }
    } else if (row->returns.kind != device_value_kind::NOTHING) {
      /// a list has nowhere to go in a program yet: it reads 0
      const bool decimal = call.result.kind == device_value_kind::DECIMAL;
      device->write_return_register(decimal ? std::bit_cast<uint64_t>(call.result.decimal) : static_cast<uint64_t>(call.result.integer));
    }
    device->write_flag_register(call.status);
  }

  void command_device::call(const function_descriptor& row, device_call& call) {
    OTHER_ASSERT(row.run != nullptr, "'{}.{}' has no function under it", device_name(), row.name);
    OTHER_ASSERT(call.arguments.size() == row.params.size(), "'{}.{}' takes {} arguments and was given {}", device_name(), row.name, row.params.size(), call.arguments.size());
    PROFILE_SECTION("command_device::call");
    if (!serves(call.host)) {
      call.fail(VM_DEVICE_UNAVAILABLE);
      return;
    }
    row.run(*this, call);
  }

}  // namespace other
