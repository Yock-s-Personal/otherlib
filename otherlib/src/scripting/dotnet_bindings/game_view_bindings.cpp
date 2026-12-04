/**
 * \file scripting/dotnet_bindings/game_view_bindings.cpp
 **/
#include "scripting/dotnet_bindings/game_view_bindings.hpp"

#include <glm/glm.hpp>

#include "core/logger.hpp"

#include "scripting/main_thread_only.hpp"
#include "scripting/script_camera.hpp"
#include "scripting/script_window.hpp"

namespace other {
  namespace bindings {

    natural_t native_camera_main() {
      ASSERT_MAIN_THREAD();
      return script_camera::main_camera();
    }

    nbool32 native_camera_set_main(const natural_t object_id) {
      ASSERT_MAIN_THREAD();
      if (!script_camera::set_main_camera(object_id)) {
        CORE_LOG_ERROR("Object {} was not made the main camera: the scene has no such object, or it has no camera.", object_id);
        return 0;
      }
      return 1;
    }

    void native_camera_view_size(float* out_size) {
      ASSERT_MAIN_THREAD();
      OTHER_ASSERT(out_size != nullptr, "The view's size is written somewhere.");
      const glm::vec2 size = script_camera::view_size();
      out_size[0] = size.x;
      out_size[1] = size.y;
    }

    nbool32 native_camera_screen_ray(const natural_t camera, const float x, const float y, float* out_line) {
      ASSERT_MAIN_THREAD();
      OTHER_ASSERT(out_line != nullptr, "A ray is written somewhere.");
      const opt<ray> line = script_camera::screen_ray(camera, { x, y });
      if (!line.has_value()) {
        return 0;
      }
      for (glm::length_t i = 0; i < 3; ++i) {
        out_line[i] = line->origin[i];
        out_line[3 + i] = line->direction[i];
      }
      return 1;
    }

    nbool32 native_camera_world_to_screen(const natural_t camera, const float* point, float* out_point) {
      ASSERT_MAIN_THREAD();
      OTHER_ASSERT(point != nullptr && out_point != nullptr, "A point is read from somewhere and written somewhere.");
      const opt<glm::vec3> drawn_at = script_camera::world_to_screen(camera, { point[0], point[1], point[2] });
      if (!drawn_at.has_value()) {
        return 0;
      }
      out_point[0] = drawn_at->x;
      out_point[1] = drawn_at->y;
      out_point[2] = drawn_at->z;
      return 1;
    }

    void native_window_size(int32_t* out_size) {
      ASSERT_MAIN_THREAD();
      OTHER_ASSERT(out_size != nullptr, "The window's size is written somewhere.");
      const glm::ivec2 size = script_window::size();
      out_size[0] = size.x;
      out_size[1] = size.y;
    }

    nbool32 native_window_set_size(const int32_t width, const int32_t height) {
      ASSERT_MAIN_THREAD();
      return script_window::set_size({ width, height }) ? 1 : 0;
    }

    nbool32 native_window_fullscreen() {
      ASSERT_MAIN_THREAD();
      return script_window::fullscreen() ? 1 : 0;
    }

    nbool32 native_window_set_fullscreen(const nbool32 fullscreen) {
      ASSERT_MAIN_THREAD();
      return script_window::set_fullscreen(fullscreen != 0) ? 1 : 0;
    }

    const char* native_window_title() {
      ASSERT_MAIN_THREAD();
      return returned_string(script_window::title());
    }

    nbool32 native_window_set_title(const char* title) {
      ASSERT_MAIN_THREAD();
      return script_window::set_title(title != nullptr ? title : "") ? 1 : 0;
    }

    nbool32 native_window_has_keyboard() {
      ASSERT_MAIN_THREAD();
      return script_window::has_keyboard() ? 1 : 0;
    }

    nbool32 native_window_in_editor() {
      ASSERT_MAIN_THREAD();
      return script_window::in_editor() ? 1 : 0;
    }

    void native_application_quit() {
      ASSERT_MAIN_THREAD();
      script_window::quit();
    }

  }  // namespace bindings
}  // namespace other
