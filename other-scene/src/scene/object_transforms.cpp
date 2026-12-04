/**
 * \file scene/object_transforms.cpp
 **/
#include "scene/object_transforms.hpp"

#include <algorithm>
#include <cmath>

#include "core/profiler.hpp"

#include "scene/scene.hpp"

namespace other {
  namespace object_transforms {
    namespace {

      constexpr float kMinScale = 1e-6f;

      glm::vec3 scale_of(const glm::mat4& matrix) {
        return { glm::length(glm::vec3(matrix[0])), glm::length(glm::vec3(matrix[1])), glm::length(glm::vec3(matrix[2])) };
      }

      /// the turn of a matrix that also sizes: its axes, each made of length one
      glm::quat rotation_of(const glm::mat4& matrix) {
        const glm::vec3 scale = scale_of(matrix);
        const glm::mat3 turn{
          glm::vec3(matrix[0]) / std::max(scale.x, kMinScale),
          glm::vec3(matrix[1]) / std::max(scale.y, kMinScale),
          glm::vec3(matrix[2]) / std::max(scale.z, kMinScale)
        };
        return glm::normalize(glm::quat_cast(turn));
      }

      /// what the object's own transform is placed under; nothing for one at the top
      glm::mat4 parent_world_of(const scene& in, const natural_t object) {
        const scene_object* parent = in.get_parent(object);
        return parent != nullptr ? in.get_world_transform(parent->id) : glm::mat4(1.f);
      }

    }  // namespace

    glm::quat look_rotation(const glm::vec3& forward, const glm::vec3& up) {
      const float length = glm::length(forward);
      if (length <= 0.f) {
        return glm::quat(1.f, 0.f, 0.f, 0.f);
      }
      const glm::vec3 f = forward / length;
      glm::vec3 r = glm::cross(up, f);
      if (glm::dot(r, r) <= 1e-10f) {
        /// up is along forward and says nothing: any up that is not will do
        r = glm::cross(std::abs(f.y) < 0.99f ? glm::vec3(0.f, 1.f, 0.f) : glm::vec3(1.f, 0.f, 0.f), f);
      }
      r = glm::normalize(r);
      const glm::vec3 u = glm::cross(f, r);
      return glm::normalize(glm::quat_cast(glm::mat3{ r, u, f }));
    }

    glm::vec3 world_position(const scene& in, const natural_t object) {
      return glm::vec3(in.get_world_transform(object)[3]);
    }

    glm::quat world_rotation(const scene& in, const natural_t object) {
      return rotation_of(in.get_world_transform(object));
    }

    glm::vec3 world_scale(const scene& in, const natural_t object) {
      return scale_of(in.get_world_transform(object));
    }

    void set_world_position(scene& in, const natural_t object, const glm::vec3& position) {
      in.get_transform(object).local_position = glm::vec3(glm::inverse(parent_world_of(in, object)) * glm::vec4(position, 1.f));
    }

    void set_world_rotation(scene& in, const natural_t object, const glm::quat& rotation) {
      in.get_transform(object).local_rotation_quat = glm::normalize(glm::inverse(rotation_of(parent_world_of(in, object))) * rotation);
    }

    glm::vec3 forward(const scene& in, const natural_t object) {
      return world_rotation(in, object) * glm::vec3(0.f, 0.f, 1.f);
    }

    glm::vec3 right(const scene& in, const natural_t object) {
      return world_rotation(in, object) * glm::vec3(1.f, 0.f, 0.f);
    }

    glm::vec3 up(const scene& in, const natural_t object) {
      return world_rotation(in, object) * glm::vec3(0.f, 1.f, 0.f);
    }

    glm::vec3 point_to_world(const scene& in, const natural_t object, const glm::vec3& point) {
      return glm::vec3(in.get_world_transform(object) * glm::vec4(point, 1.f));
    }

    glm::vec3 point_to_local(const scene& in, const natural_t object, const glm::vec3& point) {
      return glm::vec3(glm::inverse(in.get_world_transform(object)) * glm::vec4(point, 1.f));
    }

    glm::vec3 direction_to_world(const scene& in, const natural_t object, const glm::vec3& direction) {
      return world_rotation(in, object) * direction;
    }

    glm::vec3 direction_to_local(const scene& in, const natural_t object, const glm::vec3& direction) {
      return glm::inverse(world_rotation(in, object)) * direction;
    }

    void look_at(scene& in, const natural_t object, const glm::vec3& target, const glm::vec3& up) {
      PROFILE_SECTION("object_transforms::look_at");
      const glm::vec3 to = target - world_position(in, object);
      if (glm::dot(to, to) <= 1e-12f) {
        return;
      }
      set_world_rotation(in, object, look_rotation(to, up));
    }

    void move_by(scene& in, const natural_t object, const glm::vec3& by) {
      set_world_position(in, object, world_position(in, object) + by);
    }

    void turn_by(scene& in, const natural_t object, const glm::vec3& axis, const float degrees) {
      const float length = glm::length(axis);
      if (length <= 0.f) {
        return;
      }
      set_world_rotation(in, object, glm::angleAxis(glm::radians(degrees), axis / length) * world_rotation(in, object));
    }

  }  // namespace object_transforms
}  // namespace other
