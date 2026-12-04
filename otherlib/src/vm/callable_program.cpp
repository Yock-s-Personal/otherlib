/**
 * \file vm/callable_program.cpp
 **/
#include "vm/callable_program.hpp"

#include <algorithm>
#include <array>
#include <bit>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "core/logger.hpp"
#include "core/profiler.hpp"
#include "thread/thread_safety.hpp"

#include "vm/device_utils.hpp"
#include "vm/vm.hpp"

namespace other {
  namespace {

    /// what a handler is handed of an event's data: a number as it is, and 0 for anything
    ///  a register cannot hold
    uint64_t number_of(const value& data) {
      if (data.is_empty()) {
        return 0;
      }
      switch (data.type()) {
        case value_type::OEBOOL: return static_cast<const bool&>(data) ? 1 : 0;
        case value_type::INT8: return static_cast<uint64_t>(static_cast<const int8_t&>(data));
        case value_type::INT16: return static_cast<uint64_t>(static_cast<const int16_t&>(data));
        case value_type::INT32: return static_cast<uint64_t>(static_cast<const int32_t&>(data));
        case value_type::INT64: return static_cast<uint64_t>(static_cast<const int64_t&>(data));
        case value_type::UINT8: return static_cast<const uint8_t&>(data);
        case value_type::UINT16: return static_cast<const uint16_t&>(data);
        case value_type::UINT32: return static_cast<const uint32_t&>(data);
        case value_type::UINT64: return static_cast<const uint64_t&>(data);
        default: return 0;
      }
    }

    /// a whole number is a float where a float is taken, as it is in a script
    double decimal_of(const value& data) {
      if (data.is_empty()) {
        return 0.0;
      }
      switch (data.type()) {
        case value_type::FLOAT: return static_cast<double>(static_cast<const float&>(data));
        case value_type::DOUBLE: return static_cast<const double&>(data);
        default: return static_cast<double>(static_cast<int64_t>(number_of(data)));
      }
    }

    /// x y z w, and zeros for what is no vector of that size
    std::array<double, 4> parts_of(const value& data, const device_value_kind kind) {
      if (data.is_empty()) {
        return {};
      }
      if (kind == device_value_kind::VEC2 && data.type() == value_type::VEC2) {
        const glm::vec2& held = static_cast<const glm::vec2&>(data);
        return { held.x, held.y, 0.0, 0.0 };
      }
      if (kind == device_value_kind::VEC3 && data.type() == value_type::VEC3) {
        const glm::vec3& held = static_cast<const glm::vec3&>(data);
        return { held.x, held.y, held.z, 0.0 };
      }
      if (kind == device_value_kind::VEC4 && data.type() == value_type::VEC4) {
        const glm::vec4& held = static_cast<const glm::vec4&>(data);
        return { held.x, held.y, held.z, held.w };
      }
      if (kind == device_value_kind::QUAT && data.type() == value_type::QUATERNION) {
        const glm::quat& held = static_cast<const glm::quat&>(data);
        return { held.x, held.y, held.z, held.w };
      }
      return {};
    }

    /// an event's data as the kind a handler takes it, in the one register it is handed
    ///  in. data of another kind comes as nothing: 0, an empty text, a vector of zeros. a
    ///  text and a vector are kept after the program, for as long as the call
    uint64_t handed_as(other_command_device* device, const callable_block& block, const value& data) {
      const device_value_kind kind = block.takes.empty() ? device_value_kind::INTEGER : block.takes.front();
      switch (kind) {
        case device_value_kind::DECIMAL: return std::bit_cast<uint64_t>(decimal_of(data));
        case device_value_kind::BOOLEAN: return number_of(data) != 0 ? 1 : 0;
        case device_value_kind::TEXT: {
          const std::string text = !data.is_empty() && data.type() == value_type::STRING ? data.as_string() : std::string{};
          return detail::keep_device_text(device, text).value_or(0);
        }

        case device_value_kind::VEC2:
        case device_value_kind::VEC3:
        case device_value_kind::VEC4:
        case device_value_kind::QUAT: {
          const std::array<double, 4> parts = parts_of(data, kind);
          return detail::keep_device_decimals(device, { parts.data(), device_value_parts(kind) }).value_or(0);
        }

        default: return number_of(data);
      }
    }

    std::string described(const callable_block& block) {
      switch (block.kind) {
        case callable_kind::FUNCTION: return std::format("the function '{}'", block.key);
        case callable_kind::EVENT: return std::format("the handler of the event '{}'", block.key);
        case callable_kind::SCENE_EXIT:
          return block.other.empty() ? std::format("the handler of leaving '{}'", block.key) : std::format("the handler of leaving '{}' for '{}'", block.key, block.other);
        case callable_kind::SCENE_ENTER:
          return block.other.empty() ? std::format("the handler of entering '{}'", block.key) : std::format("the handler of entering '{}' from '{}'", block.key, block.other);
        case callable_kind::MAIN: return "the main file's statements";
        default: return "a block";
      }
    }

  }  // namespace

  callable_program::~callable_program() {
    clear();
  }

  void callable_program::attach(other_command_device* loaded_in, ostd::vector<callable_block> blocks, event_system* listened_on) {
    OTHER_ASSERT(loaded_in != nullptr, "A program is attached with the device it is loaded in.");
    PROFILE_SECTION("callable_program::attach");
    clear();
    device = loaded_in;
    table = std::move(blocks);
    events = listened_on;
    if (events == nullptr) {
      return;
    }

    /// one listener an event, however many handlers it has: they run in the table's order
    ostd::vector<std::string> listened;
    for (const callable_block& block : table) {
      if (block.kind != callable_kind::EVENT || std::ranges::contains(listened, block.key)) {
        continue;
      }
      listened.push_back(block.key);
      const natural_t event_id = events->register_event(block.key);
      const event_system::listener_id on_event = events->add_listener(event_id, [this, name = block.key](const value& data) { raised(name, data); });
      if (on_event == 0) {
        CORE_LOG_ERROR("[VM] The event '{}' could not be listened to; the program's handlers of it will not run.", block.key);
        continue;
      }
      listeners.push_back({ .event_id = event_id, .on_event = on_event });
    }
  }

  void callable_program::clear() {
    for (const listener& entry : listeners) {
      events->remove_listener(entry.event_id, entry.on_event);
    }
    listeners.clear();
    table.clear();
    device = nullptr;
    events = nullptr;

    std::scoped_lock lock(queue_mutex);
    queue.clear();
  }

  bool callable_program::has(callable_kind kind, const std::string_view key, const std::string_view other) const {
    return std::ranges::any_of(table, [&](const callable_block& block) -> bool { return block.kind == kind && block.key == key && block.other == other; });
  }

  size_t callable_program::call_all(callable_kind kind, const std::string_view key, const std::string_view other, std::span<const uint64_t> arguments) {
    return call_matching(kind, key, other, arguments, nullptr);
  }

  size_t callable_program::call_handlers(const std::string& name, const value& data) {
    return call_matching(callable_kind::EVENT, name, {}, {}, &data);
  }

  size_t callable_program::call_matching(callable_kind kind, const std::string_view key, const std::string_view other, std::span<const uint64_t> arguments, const value* handed) {
    if (device == nullptr) {
      return 0;
    }
    PROFILE_SECTION("callable_program::call_matching");
    if (calls_in_flight >= kDeepestCall) {
      CORE_LOG_ERROR("[VM] A block of the project's program was not run: {} calls into the program are already under way, each made by the one before.", calls_in_flight);
      return 0;
    }

    size_t came_back = 0;
    ++calls_in_flight;
    /// by index, and against the table as it is: a block may do anything a script can
    for (size_t i = 0; i < table.size() && device != nullptr; ++i) {
      if (table[i].kind != kind || table[i].key != key || table[i].other != other) {
        continue;
      }
      /// what a handler is handed is kept after the program, and given back with the call
      const uint16_t kept_scratch = device->scratch_used;
      const uint64_t one = handed != nullptr ? handed_as(device, table[i], *handed) : 0;
      const vm::call_result result = vm::call(device, table[i].address, handed != nullptr ? std::span<const uint64_t>{ &one, 1 } : arguments);
      device->scratch_used = kept_scratch;
      if (result.returned) {
        ++came_back;
      } else if (i < table.size()) {
        CORE_LOG_ERROR("[VM] {} of the project's program did not come back: {}.", described(table[i]), result.stopped_by);
      }
    }
    --calls_in_flight;
    return came_back;
  }

  /// a device is run from the main thread only. an event raised on another is kept until the
  ///  main thread asks for what is waiting
  void callable_program::raised(const std::string& name, const value& data) {
    if (is_on_main_thread()) {
      call_handlers(name, data);
      return;
    }
    std::scoped_lock lock(queue_mutex);
    queue.push_back({ .name = name, .data = data });
  }

  void callable_program::deliver_queued() {
    ostd::vector<queued_event> waiting;
    {
      std::scoped_lock lock(queue_mutex);
      waiting.swap(queue);
    }
    for (const queued_event& event : waiting) {
      call_handlers(event.name, event.data);
    }
  }

}  // namespace other
