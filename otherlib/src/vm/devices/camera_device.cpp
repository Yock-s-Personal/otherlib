/**
 * \file vm/devices/camera_device.cpp
 **/
#include "vm/devices/camera_device.hpp"

#include <glm/glm.hpp>

#include "core/logger.hpp"

#include "scripting/other_abi.hpp"
#include "scripting/script_camera.hpp"
#include "scripting/script_window.hpp"
#include "vm/vm_error.hpp"

namespace other {
  namespace {

    using dk = device_value_kind;
    using cd = camera_device;
    using wd = window_device;

    device_value vec3_value(const glm::vec3& value) {
      device_value made = { .kind = dk::VEC3 };
      made.components[0] = value.x;
      made.components[1] = value.y;
      made.components[2] = value.z;
      return made;
    }

    void give_vec2(device_call& call, const glm::vec2& value) {
      call.result = { .kind = dk::VEC2 };
      call.result.components[0] = value.x;
      call.result.components[1] = value.y;
    }

    void main_camera(command_device&, device_call& call) {
      call.give_object(script_camera::main_camera());
    }

    void set_main_camera(command_device&, device_call& call) {
      if (abi::oe_scene_or_none() == nullptr) {
        call.fail(VM_NO_ACTIVE_SCENE);
      } else if (!script_camera::set_main_camera(call.id(0))) {
        CORE_LOG_ERROR("[VM] object {} was not made the main camera: the scene has no such object, or it has no camera", call.id(0));
        call.fail(VM_BAD_ARGUMENT);
      }
    }

    void view_size(command_device&, device_call& call) {
      give_vec2(call, script_camera::view_size());
    }

    /// which camera a row is asked of: the main one, or the object its first value names
    enum class of : uint8_t {
      MAIN,
      OBJECT,
    };

    /// a line that is none is still a line's two values, so that what was asked is given
    template <of Whose>
    void screen_ray(command_device&, device_call& call) {
      const size_t at = Whose == of::OBJECT ? 1 : 0;
      const natural_t camera_object = Whose == of::OBJECT ? call.id(0) : 0;
      const float* point = call.arguments[at].components;
      const opt<ray> line = script_camera::screen_ray(camera_object, { point[0], point[1] });
      ostd::vector<device_value> values;
      values.push_back(vec3_value(line.has_value() ? line->origin : glm::vec3{ 0.f }));
      values.push_back(vec3_value(line.has_value() ? line->direction : glm::vec3{ 0.f }));
      call.give_struct(std::move(values));
      if (!line.has_value()) {
        call.fail(abi::oe_scene_or_none() == nullptr ? VM_NO_ACTIVE_SCENE : VM_BAD_ARGUMENT);
      }
    }

    template <of Whose>
    void world_to_screen(command_device&, device_call& call) {
      const size_t at = Whose == of::OBJECT ? 1 : 0;
      const natural_t camera_object = Whose == of::OBJECT ? call.id(0) : 0;
      const float* point = call.arguments[at].components;
      const opt<glm::vec3> drawn_at = script_camera::world_to_screen(camera_object, { point[0], point[1], point[2] });
      call.result = vec3_value(drawn_at.value_or(glm::vec3{ 0.f }));
      if (!drawn_at.has_value()) {
        call.fail(abi::oe_scene_or_none() == nullptr ? VM_NO_ACTIVE_SCENE : VM_BAD_ARGUMENT);
      }
    }

    void window_size(command_device&, device_call& call) {
      give_vec2(call, glm::vec2(script_window::size()));
    }

    void set_window_size(command_device&, device_call& call) {
      const float* size = call.arguments[0].components;
      if (!script_window::set_size({ static_cast<int32_t>(size[0]), static_cast<int32_t>(size[1]) })) {
        call.fail(script_window::in_editor() ? VM_DEVICE_UNAVAILABLE : VM_BAD_ARGUMENT);
      }
    }

    void fullscreen(command_device&, device_call& call) {
      call.give_boolean(script_window::fullscreen());
    }

    void set_fullscreen(command_device&, device_call& call) {
      if (!script_window::set_fullscreen(call.boolean(0))) {
        call.fail(VM_DEVICE_UNAVAILABLE);
      }
    }

    void title(command_device&, device_call& call) {
      call.give_text(script_window::title());
    }

    void set_title(command_device&, device_call& call) {
      if (!script_window::set_title(call.text(0))) {
        call.fail(VM_DEVICE_UNAVAILABLE);
      }
    }

    void has_keyboard(command_device&, device_call& call) {
      call.give_boolean(script_window::has_keyboard());
    }

    void quit(command_device&, device_call&) {
      script_window::quit();
    }

    constexpr value_descriptor kLineFields[] = {
      { dk::VEC3, "origin" },
      { dk::VEC3, "direction" },
    };
    constexpr struct_descriptor kLineShape = { "Ray", kLineFields };

    constexpr value_descriptor kNothing = { dk::NOTHING, "nothing" };
    constexpr value_descriptor kLine = { dk::STRUCT, "ray", {}, &kLineShape };
    constexpr value_descriptor kFlag = { dk::BOOLEAN, "flag" };
    constexpr value_descriptor kSize = { dk::VEC2, "size" };

    constexpr value_descriptor kObject[] = { { dk::OBJECT, "object" } };
    constexpr value_descriptor kScreenPoint[] = { { dk::VEC2, "point" } };
    constexpr value_descriptor kCameraScreenPoint[] = { { dk::OBJECT, "camera" }, { dk::VEC2, "point" } };
    constexpr value_descriptor kWorldPoint[] = { { dk::VEC3, "point" } };
    constexpr value_descriptor kCameraWorldPoint[] = { { dk::OBJECT, "camera" }, { dk::VEC3, "point" } };
    constexpr value_descriptor kSizeParams[] = { { dk::VEC2, "size" } };
    constexpr value_descriptor kFlagParams[] = { { dk::BOOLEAN, "fullscreen" } };
    constexpr value_descriptor kTitleParams[] = { { dk::TEXT, "title" } };

    // clang-format off
    constexpr function_descriptor kCameraFunctions[] = {
      { cd::MAIN,               "main",               {},                 { dk::OBJECT, "camera" },  &main_camera,                 VM_SE_READS_HOST },
      { cd::SET_MAIN,           "set_main",           kObject,            kNothing,                  &set_main_camera,             VM_SE_WRITES_HOST },
      { cd::VIEW_SIZE,          "view_size",          {},                 kSize,                     &view_size,                   VM_SE_READS_HOST },
      { cd::SCREEN_RAY,         "screen_ray",         kScreenPoint,       kLine,                     &screen_ray<of::MAIN>,        VM_SE_READS_HOST },
      { cd::SCREEN_RAY_OF,      "screen_ray_of",      kCameraScreenPoint, kLine,                     &screen_ray<of::OBJECT>,      VM_SE_READS_HOST },
      { cd::WORLD_TO_SCREEN,    "world_to_screen",    kWorldPoint,        { dk::VEC3, "point" },     &world_to_screen<of::MAIN>,   VM_SE_READS_HOST },
      { cd::WORLD_TO_SCREEN_OF, "world_to_screen_of", kCameraWorldPoint,  { dk::VEC3, "point" },     &world_to_screen<of::OBJECT>, VM_SE_READS_HOST },
    };

    constexpr function_descriptor kWindowFunctions[] = {
      { wd::SIZE,           "size",           {},           kSize,                 &window_size,     VM_SE_READS_HOST },
      { wd::SET_SIZE,       "set_size",       kSizeParams,  kNothing,              &set_window_size, VM_SE_WRITES_HOST },
      { wd::FULLSCREEN,     "fullscreen",     {},           kFlag,                 &fullscreen,      VM_SE_READS_HOST },
      { wd::SET_FULLSCREEN, "set_fullscreen", kFlagParams,  kNothing,              &set_fullscreen,  VM_SE_WRITES_HOST },
      { wd::TITLE,          "title",          {},           { dk::TEXT, "title" }, &title,           VM_SE_READS_HOST },
      { wd::SET_TITLE,      "set_title",      kTitleParams, kNothing,              &set_title,       VM_SE_WRITES_HOST },
      { wd::HAS_KEYBOARD,   "has_keyboard",   {},           kFlag,                 &has_keyboard,    VM_SE_READS_HOST },
      { wd::QUIT,           "quit",           {},           kNothing,              &quit,            VM_SE_WRITES_HOST },
    };
    // clang-format on

  }  // namespace

  std::span<const function_descriptor> camera_device::functions() const {
    return kCameraFunctions;
  }

  std::span<const function_descriptor> window_device::functions() const {
    return kWindowFunctions;
  }

}  // namespace other
