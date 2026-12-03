/**
 * \file object/character_controller_component.hpp
 **/
#ifndef OTHER_SCENE_OBJECT_CHARACTER_CONTROLLER_COMPONENT_HPP
#define OTHER_SCENE_OBJECT_CHARACTER_CONTROLLER_COMPONENT_HPP

#include <algorithm>

#include <glm/glm.hpp>

#include "core/defines.hpp"
#include "serialization/reflection.hpp"

#include "physics_world/physics_body.hpp"

#include "object/component_needs.hpp"

namespace other {

  struct physics_component;

  /// a thing that walks. while the scene plays it goes where a script asks by move, stops
  ///  at what is in its way and slides along it, goes up a step and a slope it can, falls
  ///  where nothing holds it and knows what it stands on. it needs a body, which it keeps
  ///  kinematic with a capsule that fits, so a ray, a trigger and a contact meet it as they
  ///  meet any body. its object's place is the middle of the capsule
  struct character_controller_component {
    /// from the bottom of the capsule to its top
    float height = 1.8f;
    float radius = 0.3f;
    float step_height = 0.3f;
    /// degrees from level
    float slope_limit = 45.f;
    float skin = 0.02f;
    float gravity_factor = 1.f;

    /// -- what follows is while the scene plays, and is not saved

    /// what was asked of it since its last step
    glm::vec3 pending_move = {};
    /// the speed it has of its own: what it was thrown at, and what falling has made of it
    glm::vec3 kept_velocity = {};
    /// thrown since its last step: the ground it is on does not hold it this step
    bool launched = false;

    /// how fast it went over its last step
    glm::vec3 velocity = {};
    bool grounded = false;
    /// the object it stands on; 0 for none
    natural_t ground_object_id = 0;
    glm::vec3 ground_normal = { 0.f, 1.f, 0.f };
    glm::vec3 ground_velocity = {};

    /// where it was a step ago and where it is, in the world, and where its object was
    ///  last put between the two to be shown. nothing until it has taken a step
    bool walking = false;
    glm::vec3 previous_position = {};
    glm::vec3 current_position = {};
    glm::vec3 shown_position = {};

    /// goes by that much at its next step, beside what falling does
    void move(const glm::vec3& by) { pending_move += by; }

    /// is thrown at that speed, which falling then bends. thrown from the ground with
    ///  nothing to lift it, it is on the ground again at once
    void launch(const glm::vec3& at) {
      kept_velocity = at;
      launched = true;
    }

    /// half the straight part of its capsule. a height or a radius that is no size at
    ///  all is taken as none
    float half_height() const { return std::max(height * 0.5f - std::max(radius, 0.f), 0.f); }

    /// as one that has not walked: for a scene that starts to play
    void forget_walk() {
      pending_move = {};
      kept_velocity = {};
      launched = false;
      velocity = {};
      grounded = false;
      ground_object_id = 0;
      ground_normal = { 0.f, 1.f, 0.f };
      ground_velocity = {};
      walking = false;
    }
  };

  /// makes a body's settings those of what the controller walks as: kinematic, a capsule
  ///  of its height and radius, and nothing a thing passes through. the rest is left
  void fit_character_body(const character_controller_component& controller, physics_body::settings& body);

  /// it walks as a body, which it shapes when it is added
  template <>
  struct component_needs<character_controller_component> {
    using needed = needs<physics_component>;

    static void set_up(scene& in, natural_t object);
  };

}  // namespace other

OTHER_REFLECT(
  other::character_controller_component,
  field(height, other::attr::serializable("Height"), other::attr::tooltip("From the bottom of its capsule to the top. Its object's place is the middle.")),
  field(radius, other::attr::serializable("Radius")),
  field(step_height, other::attr::serializable("Step Height"), other::attr::tooltip("The highest thing it goes up as a step. 0 for none.")),
  field(slope_limit, other::attr::serializable("Slope Limit"), other::attr::clamp<float>(0.f, 89.f), other::attr::tooltip("The steepest ground it stands and walks on, in degrees from level.")),
  field(skin, other::attr::serializable("Skin"), other::attr::clamp<float>(0.001f, 0.2f), other::attr::tooltip("How far from what it meets it stays.")),
  field(gravity_factor, other::attr::serializable("Gravity Factor"), other::attr::tooltip("Multiplies gravity for it. At 0 it does not fall, and a script moves it up and down.")))

#endif  // OTHER_SCENE_OBJECT_CHARACTER_CONTROLLER_COMPONENT_HPP
