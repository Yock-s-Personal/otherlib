/**
 * \file vm/devices/time_device.cpp
 **/
#include "vm/devices/time_device.hpp"

#include "scripting/game_time.hpp"
#include "scripting/other_abi.hpp"
#include "vm/vm_error.hpp"

namespace other {
  namespace {

    void delta(command_device&, device_call& call) {
      call.give_decimal(game_time::delta(call.host, abi::oe_scene_or_none()));
    }

    void unscaled_delta(command_device&, device_call& call) {
      call.give_decimal(game_time::real_delta(call.host));
    }

    void fixed_step(command_device&, device_call& call) {
      call.give_decimal(game_time::fixed_step());
    }

    void scene_time(command_device&, device_call& call) {
      call.give_decimal(game_time::scene_time(abi::oe_scene_or_none()));
    }

    void elapsed(command_device&, device_call& call) {
      call.give_decimal(game_time::elapsed(call.host));
    }

    void frame(command_device&, device_call& call) {
      call.give_integer(static_cast<int64_t>(game_time::frame_count(call.host)));
    }

    void scale(command_device&, device_call& call) {
      call.give_decimal(game_time::scale(abi::oe_scene_or_none()));
    }

    void set_scale(command_device&, device_call& call) {
      if (!game_time::set_scale(abi::oe_scene_or_none(), call.decimal(0))) {
        call.fail(VM_BAD_ARGUMENT);
      }
    }

    void paused(command_device&, device_call& call) {
      call.give_boolean(game_time::paused(abi::oe_scene_or_none()));
    }

    void set_paused(command_device&, device_call& call) {
      if (!game_time::set_paused(abi::oe_scene_or_none(), call.boolean(0))) {
        call.fail(VM_NO_ACTIVE_SCENE);
      }
    }

    constexpr value_descriptor kNothing = { device_value_kind::NOTHING, "nothing" };
    constexpr value_descriptor kSeconds = { device_value_kind::DECIMAL, "seconds" };
    constexpr value_descriptor kScale = { device_value_kind::DECIMAL, "scale" };
    constexpr value_descriptor kScaleParams[] = { { device_value_kind::DECIMAL, "scale" } };
    constexpr value_descriptor kPausedParams[] = { { device_value_kind::BOOLEAN, "paused" } };

    // clang-format off
    constexpr function_descriptor kFunctions[] = {
      { time_device::DELTA,          "delta",          {}, kSeconds, &delta,          VM_SE_READS_HOST },
      { time_device::UNSCALED_DELTA, "unscaled_delta", {}, kSeconds, &unscaled_delta, VM_SE_READS_HOST },
      { time_device::FIXED_STEP,     "fixed_step",     {}, kSeconds, &fixed_step,     VM_SE_READS_HOST },
      { time_device::SCENE_TIME,     "scene_time",     {}, kSeconds, &scene_time,     VM_SE_READS_HOST },
      { time_device::ELAPSED,        "elapsed",        {}, kSeconds, &elapsed,        VM_SE_READS_HOST },
      { time_device::FRAME,          "frame",          {}, { device_value_kind::INTEGER, "frame" }, &frame, VM_SE_READS_HOST },
      { time_device::SCALE,          "scale",          {}, kScale, &scale,            VM_SE_READS_HOST },
      { time_device::SET_SCALE,      "set_scale",      kScaleParams, kNothing, &set_scale, VM_SE_WRITES_HOST },
      { time_device::PAUSED,         "paused",         {}, { device_value_kind::BOOLEAN, "paused" }, &paused, VM_SE_READS_HOST },
      { time_device::SET_PAUSED,     "set_paused",     kPausedParams, kNothing, &set_paused, VM_SE_WRITES_HOST },
    };
    // clang-format on

  }  // namespace

  std::span<const function_descriptor> time_device::functions() const {
    return kFunctions;
  }

}  // namespace other
