/**
 * \file object/transform.hpp
 **/
#ifndef OTHER_SCENE_OBJECT_TRANSFORM_HPP
#define OTHER_SCENE_OBJECT_TRANSFORM_HPP

#include "math/definitions.hpp"
#include "math/euler.hpp"
#include "math/matrix.hpp"
#include "math/orthonormal_basis.hpp"
#include "serialization/reflection.hpp"

namespace other {

  struct transform {
    orthonormal_basis local_basis = orthonormal_basis(glm::vec3(0, 1, 0));
    glm::vec3 local_position = { 0, 0, 0 };
    glm::vec3 local_scale = { 1, 1, 1 };
    glm::quat local_rotation_quat = glm::quat();

    /// degrees, in the engine's order: see quat_from_euler
    void set_local_rotation(const glm::vec3& euler_angles) {
      local_rotation_quat = quat_from_euler(euler_angles);
    }

    glm::mat4 world_matrix(glm::mat4 parent_transform = glm::mat4(1.f)) const {
      return parent_transform * get_local_model_matrix();
    }

    /// placed, turned and sized in one step: the same matrix as the three below
    ///  multiplied together, without the multiplying
    glm::mat4 get_local_model_matrix() const {
      return compose_mat4(local_position, local_rotation_quat, local_scale);
    }

    glm::mat4 local_translation_matrix() const { return glm::translate(glm::mat4(1.0f), local_position); }
    glm::mat4 local_rotation_matrix() const { return glm::toMat4(local_rotation_quat); }
    glm::mat4 local_scale_matrix() const { return glm::scale(glm::mat4(1.0f), local_scale); }

    transform() {}
    transform(const glm::vec3& position) : local_position(position) {}
    transform(const glm::vec3& position, const glm::quat& rotation_quat) : local_position(position), local_rotation_quat(rotation_quat) {}
    transform(const glm::vec3& position, const glm::quat& rotation_quat, const glm::vec3& scale) : local_position(position), local_scale(scale), local_rotation_quat(rotation_quat) {}
    transform(const orthonormal_basis& basis, const glm::vec3& position, const glm::vec3& scale, const glm::quat& rotation_quat) : local_basis(basis), local_position(position), local_scale(scale), local_rotation_quat(rotation_quat) {}
  };

}  // namespace other

OTHER_REFLECT(
  other::transform,
  field(local_basis, other::attr::serializable(false), other::attr::tooltip("The three axes it stands on. Worked out from its rotation, and not set.")),  /// read only
  field(local_position, other::attr::serializable("Position"), other::attr::tooltip("Where it is, from its parent.")),
  field(local_scale, other::attr::serializable("Scale"), other::attr::tooltip("How many times its own size it is, along each axis.")),
  field(local_rotation_quat, other::attr::serializable("Rotation"), other::attr::tooltip("How it is turned from its parent. Shown as degrees round x, y and z.")))

#endif  // OTHER_SCENE_OBJECT_TRANSFORM_HPP