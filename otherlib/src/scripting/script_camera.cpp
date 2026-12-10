/**
 * \file scripting/script_camera.cpp
 **/
#include "scripting/script_camera.hpp"

#include "core/profiler.hpp"

#include "renderer/camera.hpp"

#include "object/camera_component.hpp"
#include "scene/scene.hpp"

#include "driver/driver.hpp"
#include "driver/systems/rendering_system.hpp"
#include "scripting/other_abi.hpp"
#include "scripting/script_assets.hpp"

namespace other {
  namespace detail {
    namespace {

      opt<glm::vec2> view_size_for_bindings = std::nullopt;

    }  // namespace

    void set_view_size_for_bindings(const opt<glm::vec2>& size) {
      view_size_for_bindings = size;
    }

  }  // namespace detail

  namespace script_camera {
    namespace {

      const camera* camera_of(const natural_t camera_object) {
        scene* active = abi::oe_scene_or_none();
        if (active == nullptr) {
          return nullptr;
        }
        if (camera_object == 0) {
          return active->get_primary_camera();
        }
        if (!active->has_object(camera_object)) {
          return nullptr;
        }
        const camera_component* held = active->try_get_component<camera_component>(camera_object);
        return held != nullptr ? &held->camera : nullptr;
      }

      /// the part of the game's picture a camera draws, as its rectangle has it. the whole
      ///  of it for one that is not a camera of the screen
      glm::vec4 rectangle_of(const natural_t camera_object) {
        const glm::vec4 whole{ 0.f, 0.f, 1.f, 1.f };
        scene* active = abi::oe_scene_or_none();
        if (active == nullptr) {
          return whole;
        }
        const natural_t main = active->main_camera();
        const natural_t object = camera_object != 0 ? camera_object : main;
        if (object == 0 || !active->has_object(object)) {
          return whole;
        }
        const camera_component* held = active->try_get_component<camera_component>(object);
        if (held == nullptr || held->target_asset_id != 0 || (object != main && !held->on_screen)) {
          return whole;
        }
        return held->rectangle;
      }

    }  // namespace

    natural_t main_camera() {
      const scene* active = abi::oe_scene_or_none();
      return active != nullptr ? active->main_camera() : 0;
    }

    bool set_main_camera(const natural_t object) {
      scene* active = abi::oe_scene_or_none();
      return active != nullptr && active->set_main_camera(object);
    }

    glm::vec2 view_size() {
      if (detail::view_size_for_bindings.has_value()) {
        return *detail::view_size_for_bindings;
      }
      driver* host = abi::oe_get_registry().get_driver();
      if (host == nullptr || !host->get_kernel().has_core_system<rendering_system>()) {
        return { 0.f, 0.f };
      }
      return host->get_kernel().get_core_system<rendering_system>().game_picture_size().value_or(glm::vec2{ 0.f, 0.f });
    }

    opt<ray> screen_ray(const natural_t camera_object, const glm::vec2& point) {
      PROFILE_SECTION_VERBOSE("script_camera::screen_ray");
      const camera* seen_through = camera_of(camera_object);
      const glm::vec2 picture = view_size();
      if (seen_through == nullptr || picture.x <= 0.f || picture.y <= 0.f) {
        return std::nullopt;
      }
      const glm::vec4 part = rectangle_of(camera_object);
      return seen_through->screen_ray(point - picture * glm::vec2{ part.x, part.y }, picture * glm::vec2{ part.z, part.w });
    }

    opt<glm::vec3> world_to_screen(const natural_t camera_object, const glm::vec3& point) {
      PROFILE_SECTION_VERBOSE("script_camera::world_to_screen");
      const camera* seen_through = camera_of(camera_object);
      const glm::vec2 picture = view_size();
      if (seen_through == nullptr || picture.x <= 0.f || picture.y <= 0.f) {
        return std::nullopt;
      }
      const glm::vec4 part = rectangle_of(camera_object);
      return seen_through->world_to_screen(point, picture * glm::vec2{ part.z, part.w }) + glm::vec3{ picture * glm::vec2{ part.x, part.y }, 0.f };
    }

    bool set_target(const natural_t camera_object, const natural_t texture_asset) {
      scene* active = abi::oe_scene_or_none();
      if (active == nullptr || !active->has_object(camera_object) || !active->has_component<camera_component>(camera_object)) {
        return false;
      }
      if (texture_asset != 0) {
        asset_handler* assets = script_assets::handler();
        const asset* made = assets != nullptr ? assets->get_asset(texture_asset) : nullptr;
        /// a file's texture is the file's: drawn into, it would not be the file's picture
        if (made == nullptr || made->asset_type != asset::TEXTURE || !made->load_path.empty()) {
          return false;
        }
      }
      active->get_component<camera_component>(camera_object)->target_asset_id = texture_asset;
      return true;
    }

    natural_t target(const natural_t camera_object) {
      scene* active = abi::oe_scene_or_none();
      if (active == nullptr || !active->has_object(camera_object) || !active->has_component<camera_component>(camera_object)) {
        return 0;
      }
      return active->get_component<camera_component>(camera_object)->target_asset_id;
    }

  }  // namespace script_camera
}  // namespace other
