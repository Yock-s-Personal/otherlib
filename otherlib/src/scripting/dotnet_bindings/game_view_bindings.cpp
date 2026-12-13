/**
 * \file scripting/dotnet_bindings/game_view_bindings.cpp
 **/
#include "scripting/dotnet_bindings/game_view_bindings.hpp"

#include <glm/glm.hpp>

#include "core/logger.hpp"

#include "renderer/rendering_api.hpp"

#include "scripting/main_thread_only.hpp"
#include "scripting/script_assets.hpp"
#include "scripting/script_camera.hpp"
#include "scripting/script_pipelines.hpp"
#include "scripting/script_window.hpp"

#include "asset/asset_handler.hpp"

namespace other {
  namespace bindings {
    namespace {

      std::string_view text_or_none(const char* text) {
        return text != nullptr ? std::string_view{ text } : std::string_view{};
      }

    }  // namespace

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

    nbool32 native_camera_set_target(const natural_t object_id, const natural_t texture_asset) {
      ASSERT_MAIN_THREAD();
      if (!script_camera::set_target(object_id, texture_asset)) {
        CORE_LOG_ERROR("Object {} does not draw into asset {}: the scene has no such object, it has no camera, or the asset is no texture a script made.", object_id, texture_asset);
        return 0;
      }
      return 1;
    }

    const char* native_camera_target(const natural_t object_id) {
      ASSERT_MAIN_THREAD();
      const natural_t texture_asset = script_camera::target(object_id);
      asset_handler* assets = script_assets::handler();
      const asset* made = texture_asset != 0 && assets != nullptr ? assets->get_asset(texture_asset) : nullptr;
      return returned_string(made != nullptr ? made->virtual_path.generic_string() : std::string{});
    }

    int32_t native_renderer_pipeline_count() {
      ASSERT_MAIN_THREAD();
      return static_cast<int32_t>(script_pipelines::names().size());
    }

    const char* native_renderer_pipeline_name(const int32_t index) {
      ASSERT_MAIN_THREAD();
      const ostd::vector<std::string> names = script_pipelines::names();
      return returned_string(index >= 0 && static_cast<size_t>(index) < names.size() ? std::string_view{ names[index] } : std::string_view{});
    }

    int32_t native_renderer_pass_count(const char* pipeline) {
      ASSERT_MAIN_THREAD();
      return static_cast<int32_t>(script_pipelines::passes(text_or_none(pipeline)).size());
    }

    const char* native_renderer_pass_name(const char* pipeline, const int32_t index) {
      ASSERT_MAIN_THREAD();
      const ostd::vector<std::string> names = script_pipelines::passes(text_or_none(pipeline));
      return returned_string(index >= 0 && static_cast<size_t>(index) < names.size() ? std::string_view{ names[index] } : std::string_view{});
    }

    nbool32 native_renderer_set_value(const char* pipeline, const char* pass, const char* name, const int32_t count, const float* numbers) {
      ASSERT_MAIN_THREAD();
      OTHER_ASSERT(numbers != nullptr, "A value is read from somewhere.");
      value given;
      switch (count) {
        case 1: given = value{ numbers[0] }; break;
        case 2: given = value{ glm::vec2{ numbers[0], numbers[1] } }; break;
        case 3: given = value{ glm::vec3{ numbers[0], numbers[1], numbers[2] } }; break;
        case 4: given = value{ glm::vec4{ numbers[0], numbers[1], numbers[2], numbers[3] } }; break;
        default: return 0;
      }
      if (!script_pipelines::set_value(text_or_none(pipeline), text_or_none(pass), text_or_none(name), given)) {
        CORE_LOG_ERROR("'{}' of the pass '{}' of the pipeline '{}' was not set: there is no such pass, or the pipeline's file sets a value of another kind under that name.",
                       text_or_none(name), text_or_none(pass), text_or_none(pipeline));
        return 0;
      }
      return 1;
    }

    nbool32 native_renderer_set_whole(const char* pipeline, const char* pass, const char* name, const int32_t number) {
      ASSERT_MAIN_THREAD();
      if (!script_pipelines::set_value(text_or_none(pipeline), text_or_none(pass), text_or_none(name), value{ number })) {
        CORE_LOG_ERROR("'{}' of the pass '{}' of the pipeline '{}' was not set: there is no such pass, or the pipeline's file sets a value of another kind under that name.",
                       text_or_none(name), text_or_none(pass), text_or_none(pipeline));
        return 0;
      }
      return 1;
    }

    int32_t native_renderer_get_value(const char* pipeline, const char* pass, const char* name, float* out_numbers) {
      ASSERT_MAIN_THREAD();
      OTHER_ASSERT(out_numbers != nullptr, "A value is written somewhere.");
      const opt<value> held = script_pipelines::value_of(text_or_none(pipeline), text_or_none(pass), text_or_none(name));
      if (!held.has_value()) {
        return 0;
      }
      switch (held->type()) {
        case value_type::INT8: out_numbers[0] = static_cast<float>(static_cast<int8_t>(*held)); return 1;
        case value_type::INT16: out_numbers[0] = static_cast<float>(static_cast<int16_t>(*held)); return 1;
        case value_type::INT32: out_numbers[0] = static_cast<float>(static_cast<int32_t>(*held)); return 1;
        case value_type::UINT8: out_numbers[0] = static_cast<float>(static_cast<uint8_t>(*held)); return 1;
        case value_type::UINT16: out_numbers[0] = static_cast<float>(static_cast<uint16_t>(*held)); return 1;
        case value_type::UINT32: out_numbers[0] = static_cast<float>(static_cast<uint32_t>(*held)); return 1;
        case value_type::FLOAT: out_numbers[0] = static_cast<float>(*held); return 1;
        case value_type::VEC2: {
          const glm::vec2 two = *held;
          out_numbers[0] = two.x;
          out_numbers[1] = two.y;
          return 2;
        }

        case value_type::VEC3: {
          const glm::vec3 three = *held;
          out_numbers[0] = three.x;
          out_numbers[1] = three.y;
          out_numbers[2] = three.z;
          return 3;
        }

        case value_type::VEC4: {
          const glm::vec4 four = *held;
          out_numbers[0] = four.x;
          out_numbers[1] = four.y;
          out_numbers[2] = four.z;
          out_numbers[3] = four.w;
          return 4;
        }

        default:
          return 0;
      }
    }

    nbool32 native_renderer_clear_value(const char* pipeline, const char* pass, const char* name) {
      ASSERT_MAIN_THREAD();
      return script_pipelines::clear_value(text_or_none(pipeline), text_or_none(pass), text_or_none(name)) ? 1 : 0;
    }

    void native_renderer_clear_values() {
      ASSERT_MAIN_THREAD();
      script_pipelines::clear_values();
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

    int32_t native_window_vsync() {
      ASSERT_MAIN_THREAD();
      return static_cast<int32_t>(script_window::vsync());
    }

    nbool32 native_window_set_vsync(const int32_t mode) {
      ASSERT_MAIN_THREAD();
      if (mode < static_cast<int32_t>(vsync_mode::OFF) || mode > static_cast<int32_t>(vsync_mode::ADAPTIVE)) {
        return 0;
      }
      return script_window::set_vsync(static_cast<vsync_mode>(mode)) ? 1 : 0;
    }

    int32_t native_window_frame_limit() {
      ASSERT_MAIN_THREAD();
      return static_cast<int32_t>(script_window::frame_limit());
    }

    nbool32 native_window_set_frame_limit(const int32_t frames_a_second) {
      ASSERT_MAIN_THREAD();
      return frames_a_second >= 0 && script_window::set_frame_limit(static_cast<natural_t>(frames_a_second)) ? 1 : 0;
    }

    float native_window_render_scale() {
      ASSERT_MAIN_THREAD();
      return script_window::render_scale();
    }

    nbool32 native_window_set_render_scale(const float scale) {
      ASSERT_MAIN_THREAD();
      return script_window::set_render_scale(scale) ? 1 : 0;
    }

    int32_t native_window_display_count() {
      ASSERT_MAIN_THREAD();
      return static_cast<int32_t>(script_window::display_count());
    }

    int32_t native_window_display() {
      ASSERT_MAIN_THREAD();
      return static_cast<int32_t>(script_window::display());
    }

    nbool32 native_window_set_display(const int32_t display) {
      ASSERT_MAIN_THREAD();
      return display >= 0 && script_window::set_display(static_cast<natural_t>(display)) ? 1 : 0;
    }

    const char* native_window_display_name(const int32_t display) {
      ASSERT_MAIN_THREAD();
      return returned_string(display >= 0 ? script_window::display_name(static_cast<natural_t>(display)) : std::string{});
    }

    int32_t native_window_display_mode_count(const int32_t display) {
      ASSERT_MAIN_THREAD();
      return display >= 0 ? static_cast<int32_t>(script_window::display_modes(static_cast<natural_t>(display)).size()) : 0;
    }

    nbool32 native_window_display_mode(const int32_t display, const int32_t index, int32_t* out_size, float* out_refresh_rate) {
      ASSERT_MAIN_THREAD();
      OTHER_ASSERT(out_size != nullptr && out_refresh_rate != nullptr, "A display's mode is written somewhere.");
      if (display < 0 || index < 0) {
        return 0;
      }
      const ostd::vector<script_window::display_mode> modes = script_window::display_modes(static_cast<natural_t>(display));
      if (static_cast<size_t>(index) >= modes.size()) {
        return 0;
      }
      out_size[0] = modes[index].size.x;
      out_size[1] = modes[index].size.y;
      *out_refresh_rate = modes[index].refresh_rate;
      return 1;
    }

    nbool32 native_window_set_fullscreen_mode(const int32_t width, const int32_t height, const float refresh_rate) {
      ASSERT_MAIN_THREAD();
      return script_window::set_fullscreen_mode({ .size = { width, height }, .refresh_rate = refresh_rate }) ? 1 : 0;
    }

    void native_application_quit() {
      ASSERT_MAIN_THREAD();
      script_window::quit();
    }

  }  // namespace bindings
}  // namespace other
