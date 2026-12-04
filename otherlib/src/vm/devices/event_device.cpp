/**
 * \file vm/devices/event_device.cpp
 **/
#include "vm/devices/event_device.hpp"

#include "core/profiler.hpp"
#include "event/event_system.hpp"

#include "driver/driver.hpp"
#include "scripting/dotnet_bindings/event_bindings.hpp"
#include "vm/device_utils.hpp"
#include "vm/vm_error.hpp"

namespace other {
  namespace {

    using dk = device_value_kind;
    using ed = event_device;

    /// the events scripts were given in the driver's place, when they were given any
    event_system* events_of(const device_call& call) {
      event_system* set = bindings::given_script_event_system();
      return set != nullptr ? set : call.host->get_event_system().get();
    }

    void trigger_event(command_device&, device_call& call) {
      events_of(call)->trigger_event(call.text(0));
    }

    /// a row has the kinds it is given fixed, so a value goes with an event by the row
    ///  of its kind
    void trigger_event_with(command_device&, device_call& call) {
      /// an event nobody has listened to has nobody to carry the value to
      if (event_system* events = events_of(call); events->has_event(call.text(0))) {
        events->trigger_event(call.text(0), detail::device_value_as_value(call.arguments[1]));
      }
    }

    constexpr value_descriptor kNothing = { dk::NOTHING, "nothing" };
    constexpr value_descriptor kTriggerEventParams[] = { { dk::TEXT, "event-name" } };
    constexpr value_descriptor kWithInt[] = { { dk::TEXT, "event-name" }, { dk::INTEGER, "value" } };
    constexpr value_descriptor kWithFloat[] = { { dk::TEXT, "event-name" }, { dk::DECIMAL, "value" } };
    constexpr value_descriptor kWithBool[] = { { dk::TEXT, "event-name" }, { dk::BOOLEAN, "value" } };
    constexpr value_descriptor kWithText[] = { { dk::TEXT, "event-name" }, { dk::TEXT, "value" } };
    constexpr value_descriptor kWithVec2[] = { { dk::TEXT, "event-name" }, { dk::VEC2, "value" } };
    constexpr value_descriptor kWithVec3[] = { { dk::TEXT, "event-name" }, { dk::VEC3, "value" } };
    constexpr value_descriptor kWithVec4[] = { { dk::TEXT, "event-name" }, { dk::VEC4, "value" } };
    constexpr value_descriptor kWithQuat[] = { { dk::TEXT, "event-name" }, { dk::QUAT, "value" } };
    constexpr value_descriptor kWithObject[] = { { dk::TEXT, "event-name" }, { dk::OBJECT, "value" } };
    constexpr value_descriptor kWithAsset[] = { { dk::TEXT, "event-name" }, { dk::ASSET, "value" } };

    // clang-format off
    constexpr function_descriptor kFunctions[] = {
      { ed::TRIGGER_EVENT,  "trigger",        kTriggerEventParams, kNothing, &trigger_event,      VM_SE_ANYTHING_POSSIBLE },
      { ed::TRIGGER_INT,    "trigger_int",    kWithInt,            kNothing, &trigger_event_with, VM_SE_ANYTHING_POSSIBLE },
      { ed::TRIGGER_FLOAT,  "trigger_float",  kWithFloat,          kNothing, &trigger_event_with, VM_SE_ANYTHING_POSSIBLE },
      { ed::TRIGGER_BOOL,   "trigger_bool",   kWithBool,           kNothing, &trigger_event_with, VM_SE_ANYTHING_POSSIBLE },
      { ed::TRIGGER_TEXT,   "trigger_text",   kWithText,           kNothing, &trigger_event_with, VM_SE_ANYTHING_POSSIBLE },
      { ed::TRIGGER_VEC2,   "trigger_vec2",   kWithVec2,           kNothing, &trigger_event_with, VM_SE_ANYTHING_POSSIBLE },
      { ed::TRIGGER_VEC3,   "trigger_vec3",   kWithVec3,           kNothing, &trigger_event_with, VM_SE_ANYTHING_POSSIBLE },
      { ed::TRIGGER_VEC4,   "trigger_vec4",   kWithVec4,           kNothing, &trigger_event_with, VM_SE_ANYTHING_POSSIBLE },
      { ed::TRIGGER_QUAT,   "trigger_quat",   kWithQuat,           kNothing, &trigger_event_with, VM_SE_ANYTHING_POSSIBLE },
      { ed::TRIGGER_OBJECT, "trigger_object", kWithObject,         kNothing, &trigger_event_with, VM_SE_ANYTHING_POSSIBLE },
      { ed::TRIGGER_ASSET,  "trigger_asset",  kWithAsset,          kNothing, &trigger_event_with, VM_SE_ANYTHING_POSSIBLE },
    };
    // clang-format on

  }  // namespace

  bool event_device::serves(driver* host) const {
    return bindings::given_script_event_system() != nullptr || (host != nullptr && host->get_kernel().has_core_system<event_driver_system>());
  }

  std::span<const function_descriptor> event_device::functions() const {
    return kFunctions;
  }

}  // namespace other
