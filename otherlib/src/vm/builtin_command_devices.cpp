/**
 * \file vm/builtin_command_devices.cpp
 **/
#include "vm/builtin_command_devices.hpp"

#include "core/profiler.hpp"

#include "vm/command_bus.hpp"
#include "vm/devices/asset_device.hpp"
#include "vm/devices/audio_device.hpp"
#include "vm/devices/camera_device.hpp"
#include "vm/devices/component_device.hpp"
#include "vm/devices/core_command_device.hpp"
#include "vm/devices/draw_device.hpp"
#include "vm/devices/event_device.hpp"
#include "vm/devices/input_device.hpp"
#include "vm/devices/material_device.hpp"
#include "vm/devices/math_device.hpp"
#include "vm/devices/object_device.hpp"
#include "vm/devices/physics_device.hpp"
#include "vm/devices/project_device.hpp"
#include "vm/devices/scene_device.hpp"
#include "vm/devices/storage_device.hpp"
#include "vm/devices/time_device.hpp"
#include "vm/devices/timer_device.hpp"
#include "vm/devices/transform_device.hpp"

namespace other {

  void register_builtin_command_devices(command_bus& bus) {
    PROFILE_SECTION("register_builtin_command_devices");
    bus.register_device(make_scope<core_command_device>());
    bus.register_device(make_scope<event_device>());
    bus.register_device(make_scope<asset_device>());
    bus.register_device(make_scope<scene_device>());
    bus.register_device(make_scope<project_device>());
    bus.register_device(make_scope<component_device>());
    bus.register_device(make_scope<time_device>());
    bus.register_device(make_scope<input_device>());
    bus.register_device(make_scope<object_device>());
    bus.register_device(make_scope<transform_device>());
    bus.register_device(make_scope<physics_device>());
    bus.register_device(make_scope<audio_device>());
    bus.register_device(make_scope<animation_device>());
    bus.register_device(make_scope<camera_device>());
    bus.register_device(make_scope<window_device>());
    bus.register_device(make_scope<storage_device>());
    bus.register_device(make_scope<material_device>());
    bus.register_device(make_scope<math_device>());
    bus.register_device(make_scope<draw_device>());
    bus.register_device(make_scope<timer_device>());
  }

}  // namespace other
