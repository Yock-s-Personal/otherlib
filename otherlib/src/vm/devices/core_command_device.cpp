/**
 * \file vm/devices/core_command_device.cpp
 **/
#include "vm/devices/core_command_device.hpp"

#include "core/logger.hpp"
#include "core/profiler.hpp"

#include "driver/driver.hpp"
#include "driver/systems/vm_system.hpp"
#include "vm/other_device.hpp"
#include "vm/vm.hpp"
#include "vm/vm_error.hpp"

namespace other {
  namespace {

    constexpr logger::level to_log_level(const int64_t level) {
      constexpr int64_t kMaxLevel = static_cast<int64_t>(logger::level::CRITICAL);
      return static_cast<logger::level>(std::clamp<int64_t>(level, 0, kMaxLevel));
    }

    /// the device whose clock and dice a call reads: the calling program's, and the
    ///  driver's own when no program called
    other_command_device* device_of(device_call& call) {
      if (call.program != nullptr) {
        return call.program;
      }
      if (call.host == nullptr || !call.host->get_kernel().has_core_system<vm_system>()) {
        call.fail(VM_DEVICE_UNAVAILABLE);
        return nullptr;
      }
      return &call.host->get_kernel().get_core_system<vm_system>().get_device();
    }

    void log(command_device&, device_call& call) {
      CORE_LOG_MESSAGE(to_log_level(call.integer(1)), "[VM: CORE.LOG] {}", call.text(0));
    }

    void log_u64(command_device&, device_call& call) {
      CORE_LOG_MESSAGE(to_log_level(call.integer(1)), "[VM: CORE.LOG_U64] {:#018x}", static_cast<uint64_t>(call.integer(0)));
    }

    void init_time(command_device&, device_call& call) {
      const other_command_device* device = device_of(call);
      call.give_integer(device == nullptr ? 0 : static_cast<int64_t>(device->device_init_time));
    }

    void time_since_init(command_device&, device_call& call) {
      const other_command_device* device = device_of(call);
      call.give_integer(device == nullptr ? 0 : static_cast<int64_t>(device->time_since_init));
    }

    void epoch_time(command_device&, device_call& call) {
      const other_command_device* device = device_of(call);
      call.give_integer(device == nullptr ? 0 : static_cast<int64_t>(device->epoch_time));
    }

    void random(command_device&, device_call& call) {
      other_command_device* device = device_of(call);
      call.give_integer(device == nullptr ? 0 : device->get_random_byte());
    }

    void error_name(command_device&, device_call& call) {
      const int64_t code = call.integer(0);
      if (code < 0 || code >= std::numeric_limits<uint16_t>::max()) {
        call.fail(VM_BAD_ARGUMENT);
        return;
      }
      call.give_text(get_vm_error_name(static_cast<vm_error>(code)));
    }

    /// for a program that waits on something only a later frame can change: asking again
    ///  in the same frame gets the same answer
    void yield(command_device&, device_call& call) {
      OTHER_ASSERT(call.program != nullptr, "core.yield is a program's alone");
      vm::add_flag(call.program, other_command_device::YIELDED);
    }

    void join(command_device&, device_call& call) {
      call.give_text(std::format("{}{}", call.text(0), call.text(1)));
    }

    void text_of_int(command_device&, device_call& call) {
      call.give_text(std::format("{}", call.integer(0)));
    }

    /// the shortest that reads back as the same 32 bits, which is what the engine keeps a
    ///  float in: 3.0 is "3", and a field's 1.2 is "1.2" and not "1.2000000476837158"
    void text_of_float(command_device&, device_call& call) {
      call.give_text(std::format("{}", static_cast<float>(call.decimal(0))));
    }

    void text_of_bool(command_device&, device_call& call) {
      call.give_text(call.boolean(0) ? "true" : "false");
    }

    void same_text(command_device&, device_call& call) {
      call.give_boolean(call.text(0) == call.text(1));
    }

    constexpr value_descriptor kLogParams[] = {
      { device_value_kind::TEXT, "msg" },
      { device_value_kind::INTEGER, "level", "Log" },
    };
    constexpr value_descriptor kLogU64Params[] = {
      { device_value_kind::INTEGER, "value" },
      { device_value_kind::INTEGER, "level", "Log" },
    };
    constexpr value_descriptor kErrorNameParams[] = {
      { device_value_kind::INTEGER, "error-code" },
    };
    constexpr value_descriptor kTwoTexts[] = {
      { device_value_kind::TEXT, "first" },
      { device_value_kind::TEXT, "second" },
    };
    constexpr value_descriptor kOneInt[] = {
      { device_value_kind::INTEGER, "value" },
    };
    constexpr value_descriptor kOneFloat[] = {
      { device_value_kind::DECIMAL, "value" },
    };
    constexpr value_descriptor kOneBool[] = {
      { device_value_kind::BOOLEAN, "value" },
    };

    constexpr value_descriptor kNothing = { device_value_kind::NOTHING, "nothing" };
    constexpr value_descriptor kNumber = { device_value_kind::INTEGER, "value" };
    constexpr value_descriptor kName = { device_value_kind::TEXT, "name" };
    constexpr value_descriptor kText = { device_value_kind::TEXT, "text" };
    constexpr value_descriptor kSame = { device_value_kind::BOOLEAN, "same" };

    constexpr function_descriptor kFunctions[] = {
      { core_command_device::LOG, "log", kLogParams, kNothing, &log, VM_SE_WRITES_HOST },
      { core_command_device::LOG_U64, "log_u64", kLogU64Params, kNothing, &log_u64, VM_SE_WRITES_HOST },
      { core_command_device::INIT_TIME, "init_time", {}, kNumber, &init_time, VM_SE_READS_HOST },
      { core_command_device::TIME_SINCE_INIT, "time_since_init", {}, kNumber, &time_since_init, VM_SE_READS_HOST },
      { core_command_device::TIME_SINCE_EPOCH, "epoch_time", {}, kNumber, &epoch_time, VM_SE_READS_HOST },
      { core_command_device::RANDOM, "random", {}, kNumber, &random, VM_SE_PURE },
      { core_command_device::ERROR_NAME, "error_name", kErrorNameParams, kName, &error_name, VM_SE_PURE },
      { core_command_device::YIELD, "yield", {}, kNothing, &yield, VM_SE_MAY_BLOCK, true },
      /// a program's alone: the text they give is kept in the program's memory
      { core_command_device::JOIN, "join", kTwoTexts, kText, &join, VM_SE_PURE, true },
      { core_command_device::TEXT_OF_INT, "text_of_int", kOneInt, kText, &text_of_int, VM_SE_PURE, true },
      { core_command_device::TEXT_OF_FLOAT, "text_of_float", kOneFloat, kText, &text_of_float, VM_SE_PURE, true },
      { core_command_device::TEXT_OF_BOOL, "text_of_bool", kOneBool, kText, &text_of_bool, VM_SE_PURE, true },
      { core_command_device::SAME_TEXT, "same_text", kTwoTexts, kSame, &same_text, VM_SE_PURE, true },
    };

    /// the logger's own numbers, so a level a script names is the level the log gets
    constexpr enum_value_descriptor kLogLevels[] = {
      { "TRACE", static_cast<uint64_t>(logger::level::TRACE) },
      { "DEBUG", static_cast<uint64_t>(logger::level::DEBUG) },
      { "INFO", static_cast<uint64_t>(logger::level::INFO) },
      { "WARN", static_cast<uint64_t>(logger::level::WARN) },
      { "ERROR", static_cast<uint64_t>(logger::level::ERR) },
      { "CRITICAL", static_cast<uint64_t>(logger::level::CRITICAL) },
    };
    constexpr enum_descriptor kEnums[] = {
      { "Log", kLogLevels },
    };

  }  // namespace

  std::span<const function_descriptor> core_command_device::functions() const {
    return kFunctions;
  }

  std::span<const enum_descriptor> core_command_device::enums() const {
    return kEnums;
  }

}  // namespace other
