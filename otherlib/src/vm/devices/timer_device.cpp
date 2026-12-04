/**
 * \file vm/devices/timer_device.cpp
 **/
#include "vm/devices/timer_device.hpp"

#include <string>

#include "core/logger.hpp"

#include "scripting/script_waits.hpp"
#include "vm/vm_error.hpp"

namespace other {
  namespace {

    void begin(device_call& call, const bool repeats, const bool unscaled) {
      if (call.text(1).empty()) {
        call.fail(VM_BAD_ARGUMENT);
        return;
      }
      /// by its name: the program may be built again before the timer is due
      std::string name{ call.text(1) };
      const natural_t id = script_waits::after(call.decimal(0), repeats, unscaled, [name = std::move(name)]() -> bool {
        if (!script_waits::call_program_function(name)) {
          CORE_LOG_ERROR("a timer was due and the project's program has no function '{}' to call; the timer is ended", name);
          return false;
        }
        return true;
      });
      if (id == 0) {
        call.fail(VM_BAD_ARGUMENT);
        return;
      }
      call.give_integer(static_cast<int64_t>(id));
    }

    void after(command_device&, device_call& call) {
      begin(call, false, false);
    }

    void every(command_device&, device_call& call) {
      begin(call, true, false);
    }

    void after_unscaled(command_device&, device_call& call) {
      begin(call, false, true);
    }

    void every_unscaled(command_device&, device_call& call) {
      begin(call, true, true);
    }

    void cancel(command_device&, device_call& call) {
      call.give_boolean(script_waits::cancel(call.id(0)));
    }

    constexpr value_descriptor kTimer = { device_value_kind::INTEGER, "timer" };
    constexpr value_descriptor kBeginParams[] = {
      { device_value_kind::DECIMAL, "seconds" },
      { .kind = device_value_kind::TEXT, .name = "function", .names_function = true },
    };
    constexpr value_descriptor kTimerParams[] = { { device_value_kind::INTEGER, "timer" } };

    // clang-format off
    constexpr function_descriptor kFunctions[] = {
      { timer_device::AFTER,          "after",          kBeginParams, kTimer, &after,          VM_SE_WRITES_HOST },
      { timer_device::EVERY,          "every",          kBeginParams, kTimer, &every,          VM_SE_WRITES_HOST },
      { timer_device::AFTER_UNSCALED, "after_unscaled", kBeginParams, kTimer, &after_unscaled, VM_SE_WRITES_HOST },
      { timer_device::EVERY_UNSCALED, "every_unscaled", kBeginParams, kTimer, &every_unscaled, VM_SE_WRITES_HOST },
      { timer_device::CANCEL,         "cancel",         kTimerParams, { device_value_kind::BOOLEAN, "cancelled" }, &cancel, VM_SE_WRITES_HOST },
    };
    // clang-format on

  }  // namespace

  std::span<const function_descriptor> timer_device::functions() const {
    return kFunctions;
  }

}  // namespace other
