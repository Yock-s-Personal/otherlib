/**
 * \file object/character_controller_component.cpp
 **/
#include "object/character_controller_component.hpp"

#include "object/physics_component.hpp"
#include "scene/scene.hpp"

namespace other {

  void fit_character_body(const character_controller_component& controller, physics_body::settings& body) {
    body.body_type = physics_body::KINEMATIC;
    body.is_trigger = false;
    body.shape.shape_kind = PHYSICS_SHAPE_CAPSULE;
    body.shape.radius = std::max(controller.radius, 0.f);
    body.shape.half_height = controller.half_height();
    body.shape.fit_render_bounds = false;
  }

  void component_needs<character_controller_component>::set_up(scene& in, natural_t object) {
    const character_controller_component* controller = in.try_get_component<character_controller_component>(object);
    physics_component* body = in.try_get_component<physics_component>(object);
    if (controller != nullptr && body != nullptr) {
      fit_character_body(*controller, body->settings);
    }
  }

}  // namespace other
