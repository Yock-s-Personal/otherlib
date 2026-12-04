/**
 * \file scripting/script_physics.cpp
 **/
#include "scripting/script_physics.hpp"

#include <format>

#include "core/profiler.hpp"

#include "physics/physics_environment.hpp"
#include "physics/physics_layers.hpp"
#include "physics_world/physics_body.hpp"
#include "physics_world/physics_world.hpp"

#include "object/physics_component.hpp"
#include "scene/object_transforms.hpp"
#include "scene/scene.hpp"

#include "scripting/other_abi.hpp"

namespace other {
  namespace script_physics {
    namespace {

      std::string_view trimmed(std::string_view text) {
        const auto blank = [](const char c) -> bool {
          return c == ' ' || c == '\t';
        };
        while (!text.empty() && blank(text.front())) {
          text.remove_prefix(1);
        }
        while (!text.empty() && blank(text.back())) {
          text.remove_suffix(1);
        }
        return text;
      }

    }  // namespace

    physics_world* world() {
      scene* active = abi::oe_scene_or_none();
      return active != nullptr ? active->physics() : nullptr;
    }

    uint32_t mask(const std::string_view names, std::string* why) {
      const physics_layers& layers = subsystem<physics_environment>::get()->layers();
      uint32_t bits = 0;
      std::string_view rest = names;
      while (!rest.empty()) {
        const size_t comma = rest.find(',');
        const std::string_view name = trimmed(rest.substr(0, comma));
        rest = comma == std::string_view::npos ? std::string_view{} : rest.substr(comma + 1);
        if (name.empty()) {
          continue;
        }
        if (const opt<uint32_t> bit = layers.bit_of(name); bit.has_value()) {
          bits |= *bit;
        } else if (why != nullptr) {
          *why = std::format("the project has no physics layer named '{}'", name);
        }
      }
      return bits;
    }

    ostd::vector<std::string> layer_names() {
      const physics_layers& layers = subsystem<physics_environment>::get()->layers();
      ostd::vector<std::string> names;
      names.reserve(layers.count());
      for (const physics_layers::layer& named : layers.all()) {
        names.push_back(named.name);
      }
      return names;
    }

    raycast_hit ray(const glm::vec3& origin, const glm::vec3& direction, const float distance, const query_filter& filter) {
      PROFILE_SECTION("script_physics::ray");
      physics_world* in = world();
      return in != nullptr ? in->cast_ray(origin, direction, distance, filter) : raycast_hit{};
    }

    ostd::vector<raycast_hit> ray_all(const glm::vec3& origin, const glm::vec3& direction, const float distance, const query_filter& filter) {
      PROFILE_SECTION("script_physics::ray_all");
      ostd::vector<raycast_hit> hits;
      if (physics_world* in = world(); in != nullptr) {
        in->cast_ray_all(origin, direction, distance, filter, hits);
      }
      return hits;
    }

    raycast_hit cast(const query_shape& shape, const glm::vec3& origin, const glm::vec3& direction, const float distance, const query_filter& filter) {
      PROFILE_SECTION("script_physics::cast");
      physics_world* in = world();
      return in != nullptr ? in->cast_shape(shape, origin, direction, distance, filter) : raycast_hit{};
    }

    ostd::vector<raycast_hit> cast_all(const query_shape& shape, const glm::vec3& origin, const glm::vec3& direction, const float distance,
                                       const query_filter& filter) {
      PROFILE_SECTION("script_physics::cast_all");
      ostd::vector<raycast_hit> hits;
      if (physics_world* in = world(); in != nullptr) {
        in->cast_shape_all(shape, origin, direction, distance, filter, hits);
      }
      return hits;
    }

    ostd::vector<natural_t> overlap(const query_shape& shape, const glm::vec3& at, const query_filter& filter) {
      PROFILE_SECTION("script_physics::overlap");
      ostd::vector<natural_t> found;
      if (physics_world* in = world(); in != nullptr) {
        in->overlap_shape(shape, at, filter, found);
      }
      return found;
    }

    glm::vec3 gravity() {
      const physics_world* in = world();
      return in != nullptr ? in->get_gravity() : glm::vec3(0.f);
    }

    bool set_gravity(const glm::vec3& gravity) {
      physics_world* in = world();
      if (in == nullptr) {
        return false;
      }
      in->set_gravity(gravity);
      return true;
    }

    physics_body* body_of(const natural_t object, physics_world** in) {
      if (in != nullptr) {
        *in = nullptr;
      }
      scene* active = abi::oe_scene_or_none();
      if (active == nullptr || active->physics() == nullptr || !active->has_object(object)) {
        return nullptr;
      }
      const physics_component* has = active->try_get_component<physics_component>(object);
      if (has == nullptr || has->body == nullptr) {
        return nullptr;
      }
      if (in != nullptr) {
        *in = active->physics();
      }
      return has->body;
    }

    bool teleport(const natural_t object, const glm::vec3& position, const glm::quat& rotation, const bool keep_velocity) {
      PROFILE_SECTION("script_physics::teleport");
      physics_world* in = nullptr;
      physics_body* body = body_of(object, &in);
      if (body == nullptr) {
        return false;
      }
      scene& active = *abi::oe_scene_or_none();
      object_transforms::set_world_position(active, object, position);
      object_transforms::set_world_rotation(active, object, rotation);
      in->teleport_body(body, active.get_world_transform(object), { .wake = true, .keep_velocity = keep_velocity });
      return true;
    }

    bool move_kinematic(const natural_t object, const glm::vec3& position, const glm::quat& rotation) {
      const physics_body* body = body_of(object);
      if (body == nullptr || body->body_type != physics_body::KINEMATIC) {
        return false;
      }
      /// a kinematic body is swept to where its object is at each step: the object is put
      ///  there, and the step does the rest
      scene& active = *abi::oe_scene_or_none();
      object_transforms::set_world_position(active, object, position);
      object_transforms::set_world_rotation(active, object, rotation);
      return true;
    }

  }  // namespace script_physics
}  // namespace other
