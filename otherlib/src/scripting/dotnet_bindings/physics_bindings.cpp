/**
 * \file scripting/dotnet_bindings/physics_bindings.cpp
 **/
#include "scripting/dotnet_bindings/physics_bindings.hpp"

#include <algorithm>
#include <string>
#include <string_view>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "core/logger.hpp"
#include "core/profiler.hpp"

#include "object/physics_joint_component.hpp"
#include "scene/scene.hpp"

#include "scripting/main_thread_only.hpp"
#include "scripting/other_abi.hpp"
#include "scripting/script_physics.hpp"

namespace other {
  namespace bindings {
    namespace {

      /// a turn of no length is no turn
      glm::quat turn_of(const float* xyzw) {
        const glm::quat given{ xyzw[3], xyzw[0], xyzw[1], xyzw[2] };
        return glm::dot(given, given) > 1e-12f ? glm::normalize(given) : glm::quat(1.f, 0.f, 0.f, 0.f);
      }

      query_shape shape_of(const int32_t kind, const float* of) {
        query_shape shape;
        shape.shape_kind = static_cast<query_shape::kind>(std::clamp(kind, 0, static_cast<int32_t>(query_shape::CAPSULE)));
        shape.radius = of[0];
        shape.half_height = of[1];
        shape.half_extents = { of[2], of[3], of[4] };
        shape.rotation = turn_of(of + 5);
        return shape;
      }

      native_physics_hit crossed(const raycast_hit& hit) {
        native_physics_hit out;
        out.found = hit.hit ? 1u : 0u;
        out.object = hit.hit ? hit.owner_object_id : 0;
        out.distance = hit.distance;
        for (glm::length_t i = 0; i < 3; ++i) {
          out.point[i] = hit.point[i];
          out.normal[i] = hit.normal[i];
        }
        return out;
      }

      const physics_joint_component* joint_of(const natural_t object_id) {
        scene* active = abi::oe_scene_or_none();
        return active != nullptr && active->has_object(object_id) ? active->try_get_component<physics_joint_component>(object_id) : nullptr;
      }

    }  // namespace

    nbool32 native_physics_cast(int32_t shape, const float* line, const float* of, uint32_t mask, nbool32 triggers, native_physics_hit* out_hit) {
      ASSERT_MAIN_THREAD();
      OTHER_ASSERT(line != nullptr && of != nullptr && out_hit != nullptr, "A cast's pointers are null.");
      PROFILE_SECTION("bindings::native_physics_cast");
      const raycast_hit hit = script_physics::cast(shape_of(shape, of), { line[0], line[1], line[2] }, { line[3], line[4], line[5] }, line[6],
                                                   { .layers = mask, .triggers = triggers != 0 });
      *out_hit = crossed(hit);
      return hit.hit;
    }

    int32_t native_physics_cast_all(int32_t shape, const float* line, const float* of, uint32_t mask, nbool32 triggers, native_physics_hit* out_hits, int32_t room) {
      ASSERT_MAIN_THREAD();
      OTHER_ASSERT(line != nullptr && of != nullptr && (out_hits != nullptr || room <= 0), "A cast's pointers are null.");
      PROFILE_SECTION("bindings::native_physics_cast_all");
      const ostd::vector<raycast_hit> hits = script_physics::cast_all(shape_of(shape, of), { line[0], line[1], line[2] }, { line[3], line[4], line[5] }, line[6],
                                                                      { .layers = mask, .triggers = triggers != 0 });
      for (size_t i = 0; i < hits.size() && i < static_cast<size_t>(std::max(room, 0)); ++i) {
        out_hits[i] = crossed(hits[i]);
      }
      return static_cast<int32_t>(hits.size());
    }

    int32_t native_physics_overlap(int32_t shape, const float* at, const float* of, uint32_t mask, nbool32 triggers, natural_t* out_objects, int32_t room) {
      ASSERT_MAIN_THREAD();
      OTHER_ASSERT(at != nullptr && of != nullptr && (out_objects != nullptr || room <= 0), "An overlap's pointers are null.");
      PROFILE_SECTION("bindings::native_physics_overlap");
      const ostd::vector<natural_t> found = script_physics::overlap(shape_of(shape, of), { at[0], at[1], at[2] }, { .layers = mask, .triggers = triggers != 0 });
      for (size_t i = 0; i < found.size() && i < static_cast<size_t>(std::max(room, 0)); ++i) {
        out_objects[i] = found[i];
      }
      return static_cast<int32_t>(found.size());
    }

    uint32_t native_physics_mask(const char* names) {
      std::string why;
      const uint32_t bits = script_physics::mask(names != nullptr ? std::string_view{ names } : std::string_view{}, &why);
      if (!why.empty()) {
        CORE_LOG_ERROR("Physics.Mask: {}", why);
      }
      return bits;
    }

    const char* native_physics_layer_names() {
      std::string lines;
      for (const std::string& name : script_physics::layer_names()) {
        if (!lines.empty()) {
          lines += '\n';
        }
        lines += name;
      }
      return returned_string(lines);
    }

    void native_physics_get_gravity(float* out_gravity) {
      ASSERT_MAIN_THREAD();
      OTHER_ASSERT(out_gravity != nullptr, "Output gravity pointer is null.");
      const glm::vec3 gravity = script_physics::gravity();
      out_gravity[0] = gravity.x;
      out_gravity[1] = gravity.y;
      out_gravity[2] = gravity.z;
    }

    void native_physics_set_gravity(float x, float y, float z) {
      ASSERT_MAIN_THREAD();
      script_physics::set_gravity({ x, y, z });
    }

    nbool32 native_physics_teleport(natural_t object_id, const float* pose, nbool32 keep_velocity) {
      ASSERT_MAIN_THREAD();
      OTHER_ASSERT(pose != nullptr, "A pose pointer is null.");
      return script_physics::teleport(object_id, { pose[0], pose[1], pose[2] }, turn_of(pose + 3), keep_velocity != 0);
    }

    nbool32 native_physics_move_kinematic(natural_t object_id, const float* pose) {
      ASSERT_MAIN_THREAD();
      OTHER_ASSERT(pose != nullptr, "A pose pointer is null.");
      return script_physics::move_kinematic(object_id, { pose[0], pose[1], pose[2] }, turn_of(pose + 3));
    }

    float native_physics_joint_force(natural_t object_id) {
      ASSERT_MAIN_THREAD();
      const physics_joint_component* joint = joint_of(object_id);
      return joint != nullptr ? joint->force : 0.f;
    }

    nbool32 native_physics_joint_broken(natural_t object_id) {
      ASSERT_MAIN_THREAD();
      const physics_joint_component* joint = joint_of(object_id);
      return joint != nullptr && joint->broken;
    }

  }  // namespace bindings
}  // namespace other
