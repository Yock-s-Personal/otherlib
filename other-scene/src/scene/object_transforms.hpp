/**
 * \file scene/object_transforms.hpp
 *
 * an object's place in the world, where a transform keeps only its place under its parent:
 * read, set, and the helpers a script asks for. forward is +z, right +x and up +y, each as
 * the object's turn in the world leaves it. every script language asks these and nothing
 * of its own
 **/
#ifndef OTHER_SCENE_SCENE_OBJECT_TRANSFORMS_HPP
#define OTHER_SCENE_SCENE_OBJECT_TRANSFORMS_HPP

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "core/defines.hpp"

namespace other {

  class scene;

  namespace object_transforms {

    /// the turn that sends +z along forward, with +y as near to up as that leaves it.
    ///  neither need be of length one; no turn for a forward of no length
    glm::quat look_rotation(const glm::vec3& forward, const glm::vec3& up);

    glm::vec3 world_position(const scene& in, natural_t object);
    glm::quat world_rotation(const scene& in, natural_t object);
    /// read only: a scale set under a turned parent would not be a scale any more
    glm::vec3 world_scale(const scene& in, natural_t object);
    void set_world_position(scene& in, natural_t object, const glm::vec3& position);
    void set_world_rotation(scene& in, natural_t object, const glm::quat& rotation);

    glm::vec3 forward(const scene& in, natural_t object);
    glm::vec3 right(const scene& in, natural_t object);
    glm::vec3 up(const scene& in, natural_t object);

    /// a point of the object's own into the world and back: placed, turned and sized
    glm::vec3 point_to_world(const scene& in, natural_t object, const glm::vec3& point);
    glm::vec3 point_to_local(const scene& in, natural_t object, const glm::vec3& point);
    /// a direction is turned and nothing else: it keeps its length
    glm::vec3 direction_to_world(const scene& in, natural_t object, const glm::vec3& direction);
    glm::vec3 direction_to_local(const scene& in, natural_t object, const glm::vec3& direction);

    /// turned where it stands so that its forward is at the point. one at the point is left
    void look_at(scene& in, natural_t object, const glm::vec3& target, const glm::vec3& up);
    /// moved in the world, whatever it is under
    void move_by(scene& in, natural_t object, const glm::vec3& by);
    /// turned where it stands, about an axis of the world. an axis of no length turns nothing
    void turn_by(scene& in, natural_t object, const glm::vec3& axis, float degrees);

  }  // namespace object_transforms
}  // namespace other

#endif  // OTHER_SCENE_SCENE_OBJECT_TRANSFORMS_HPP
