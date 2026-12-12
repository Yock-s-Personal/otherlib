/**
 * \file physics_world/physics_body.hpp
 **/
#ifndef OTHER_PHYSICS_PHYSICS_WORLD_PHYSICS_BODY_HPP
#define OTHER_PHYSICS_PHYSICS_WORLD_PHYSICS_BODY_HPP

#include "core/defines.hpp"
#include "serialization/reflection.hpp"

#include "physics_world/physics_shape.hpp"

#include "glm/fwd.hpp"

namespace other {

  struct physics_body {
    /// what settings::body_type is one of. the field is a number of 32 bits, said to be this
    ///  where it is described
    enum type : uint32_t {
      STATIC = 0,
      KINEMATIC = 1,
      DYNAMIC = 2,

      NUM_BODY_TYPES,
    };

    /// the complete AUTHORED body; pure data with a meaningful operator== so revalidation can
    ///  compare it against the built body. spawn pose is NOT here - passed to create_physics_body separately
    struct settings {
      uint32_t body_type = physics_body::STATIC;
      float mass = 1.0f;
      float friction = 0.5f;
      float restitution = 0.0f;
      float linear_damping = 0.05f;
      float angular_damping = 0.05f;
      /// per-body gravity multiplier; 0 = floats (spacesim ships)
      float gravity_factor = 1.0f;
      /// sensor body: overlaps report, nothing responds (dispatch lands with contacts)
      bool is_trigger = false;
      /// continuous collision detection for fast movers
      bool continuous_cd = false;
      /// the layers it is in, a bit for each as the project names them. the first as it stands
      uint32_t layers = 1;
      /// on: collides_with is its own, in the place of what its layers collide with
      bool own_collides_with = false;
      uint32_t collides_with = ~0u;
      physics_shape_desc shape;

      bool operator==(const settings&) const = default;
    };

    integer_t id = 0;
    uint64_t backend_id = 0;        /// the backend's own id for this body (jolt: BodyID bits)
    bool contacts_heard = false;    /// someone is told what it touches (physics_world::hear_contacts_of)
    natural_t owner_object_id = 0;  /// scene-tree id of the owning scene object

    integer_t shape_id = -1;

    bool active = false;
    /// false while its object is switched off (physics_world::set_body_in_world)
    bool in_world = true;

    physics_body::type body_type = physics_body::STATIC;
    float mass = 1.0f;

    /// worked out from the settings and the project's layers (physics_world): the layers
    ///  it is in, and the ones it collides with
    uint32_t layers_in = 1;
    uint32_t layers_collide = ~0u;

    /// what this body was last built from, for the revalidation dirty-check
    settings applied_settings;

    /// its place among the world's bodies whose pose is still changing, -1 while it rests.
    ///  only those are gone through each step and each frame (physics_world::moving_bodies)
    integer_t moving_at = -1;
    uint64_t posed_at = 0;  /// the step its pose was last taken while it was awake
    bool at_rest = false;   /// still among them and changing no more: let go once it has been shown

    /// where it was two steps ago: a frame shown a step later is between this and the
    ///  previous one while no step is running (physics_world::interpolate_active_transforms)
    glm::mat4 older_transform = glm::mat4(1.0f);
    glm::mat4 previous_transform = glm::mat4(1.0f);
    glm::mat4 current_transform = glm::mat4(1.0f);
    glm::mat4 interpolated_transform = glm::mat4(1.0f);

    glm::vec3 get_previous_position() const;
    glm::vec3 get_current_position() const;
    glm::vec3 get_interpolated_position() const;

    glm::quat get_previous_rotation() const;
    glm::quat get_current_rotation() const;
    glm::quat get_interpolated_rotation() const;

   private:
    glm::vec3 get_position_from_transform(const glm::mat4& transform) const;
    glm::quat get_rotation_from_transform(const glm::mat4& transform) const;
  };

}  // namespace other

OTHER_REFLECT(
  other::physics_body::settings,
  field(body_type, other::attr::serializable("Body Type"), other::attr::enum_of<other::physics_body::type>(),
        other::attr::clamp<uint32_t>(0, other::physics_body::NUM_BODY_TYPES - 1),
        other::attr::tooltip("Static: never moves. Kinematic: moved by code, and pushes what it meets. Dynamic: moved by forces.")),
  field(mass, other::attr::serializable("Mass")),
  field(friction, other::attr::serializable("Friction"), other::attr::clamp<float>(0.0f, 1.0f)),
  field(restitution, other::attr::serializable("Restitution"), other::attr::clamp<float>(0.0f, 1.0f), other::attr::tooltip("How much it bounces. 0 is not at all.")),
  field(linear_damping, other::attr::serializable("Linear Damping"), other::attr::tooltip("How quickly it loses its speed by itself.")),
  field(angular_damping, other::attr::serializable("Angular Damping"), other::attr::tooltip("How quickly it loses its spin by itself.")),
  field(gravity_factor, other::attr::serializable("Gravity Factor"), other::attr::tooltip("Multiplies gravity for this body alone. At 0 it floats.")),
  field(is_trigger, other::attr::serializable("Is Trigger"), other::attr::tooltip("On: it says what overlaps it and pushes nothing.")),
  field(continuous_cd, other::attr::serializable("Continuous CD"), other::attr::tooltip("Continuous collision detection, for what moves fast enough to pass through a thin thing between two steps.")),
  field(layers, other::attr::serializable("Layers"), other::attr::layer_mask(), other::attr::tooltip("The layers it is in, as the project file names them. Two bodies collide when each is in a layer the other collides with.")),
  field(own_collides_with, other::attr::serializable("Own Collides With"), other::attr::tooltip("On: it collides with the layers ticked below, and not with what the project file says its layers collide with.")),
  field(collides_with, other::attr::serializable("Collides With"), other::attr::layer_mask(), other::attr::tooltip("The layers it collides with, when it has its own.")),
  field(shape, other::attr::serializable("Collider")))

#endif  // OTHER_PHYSICS_PHYSICS_WORLD_PHYSICS_BODY_HPP
