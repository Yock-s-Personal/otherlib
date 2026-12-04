/**
 * \file scripting/script_physics.hpp
 *
 * the physics of the scene scripts are in, as a script asks it: what a line or a shape
 * meets, what a shape is in, a body put somewhere, gravity. every script language asks
 * these and nothing of its own
 **/
#ifndef OTHERLIB_SCRIPTING_SCRIPT_PHYSICS_HPP
#define OTHERLIB_SCRIPTING_SCRIPT_PHYSICS_HPP

#include <string>
#include <string_view>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "core/defines.hpp"
#include "data-structures/std_container.hpp"

#include "physics/physics_api.hpp"

namespace other {

  class physics_world;
  struct physics_body;

  namespace script_physics {

    /// the world of the scene scripts are in. null where there is no scene or it has none
    physics_world* world();

    /// the layers named, as the bits a query and a body's `layers` are: "enemies, walls".
    ///  a name the project has not is left out, and said in why
    uint32_t mask(const std::string_view names, std::string* why = nullptr);
    /// the project's layers by name, in the order their bits are in
    ostd::vector<std::string> layer_names();

    /// each gives nothing found where there is no world
    raycast_hit ray(const glm::vec3& origin, const glm::vec3& direction, float distance, const query_filter& filter);
    ostd::vector<raycast_hit> ray_all(const glm::vec3& origin, const glm::vec3& direction, float distance, const query_filter& filter);
    raycast_hit cast(const query_shape& shape, const glm::vec3& origin, const glm::vec3& direction, float distance, const query_filter& filter);
    ostd::vector<raycast_hit> cast_all(const query_shape& shape, const glm::vec3& origin, const glm::vec3& direction, float distance,
                                       const query_filter& filter);
    ostd::vector<natural_t> overlap(const query_shape& shape, const glm::vec3& at, const query_filter& filter);

    glm::vec3 gravity();
    bool set_gravity(const glm::vec3& gravity);

    /// the object's live body and the world it is in. null for an object with none
    physics_body* body_of(natural_t object, physics_world** in = nullptr);

    /// the object and its body put at a place in the world, the body woken. it is stopped
    ///  unless it is to keep its speed. false for an object with no body
    bool teleport(natural_t object, const glm::vec3& position, const glm::quat& rotation, bool keep_velocity);
    /// where a kinematic body is to be at the end of the next step: it sweeps there, and
    ///  pushes what is in the way. false for a body of another type
    bool move_kinematic(natural_t object, const glm::vec3& position, const glm::quat& rotation);

  }  // namespace script_physics

}  // namespace other

#endif  // OTHERLIB_SCRIPTING_SCRIPT_PHYSICS_HPP
