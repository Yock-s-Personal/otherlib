/**
 * \file vm/devices/event_device.cpp
 **/
#include "vm/devices/event_device.hpp"

#include "core/profiler.hpp"
#include "event/event_system.hpp"

#include "driver/driver.hpp"
#include "vm/vm_error.hpp"

namespace other {
  namespace {

    void trigger_event(command_device&, device_call& call) {
      call.host->get_event_system()->trigger_event(call.text(0));
    }

    constexpr value_descriptor kTriggerEventParams[] = {
      { device_value_kind::TEXT, "event-name" },
    };
    constexpr value_descriptor kNothing = { device_value_kind::NOTHING, "nothing" };

    constexpr function_descriptor kFunctions[] = {
      { event_device::TRIGGER_EVENT, "trigger_event", kTriggerEventParams, kNothing, &trigger_event, VM_SE_ANYTHING_POSSIBLE },
    };

  }  // namespace

  bool event_device::serves(driver* host) const {
    return host != nullptr && host->get_kernel().has_core_system<event_driver_system>();
  }

  std::span<const function_descriptor> event_device::functions() const {
    return kFunctions;
  }

}  // namespace other
