/**
 * \file object/light_component.hpp
 **/
#ifndef OTHER_SCENE_OBJECT_LIGHT_COMPONENT_HPP
#define OTHER_SCENE_OBJECT_LIGHT_COMPONENT_HPP

#include "serialization/reflection.hpp"

#include "renderer/gpu_structs.hpp"

namespace other {

  struct point_light {
    glm::vec3 position;
    glm::vec4 color;
  };

  struct direction_light {
    glm::vec3 direction;
    glm::vec4 color;
  };

  struct point_light_component {
    point_light light;
  };

  struct direction_light_component {
    direction_light light;
  };

}  // namespace other

OTHER_REFLECT(
  other::point_light,
  field(position, other::attr::serializable("Position"), other::attr::tooltip("Where it shines from, from its object's own place.")),
  field(color, other::attr::serializable("Color"), other::attr::color(), other::attr::clamp<float>(0.0f, 1.0f)))

OTHER_REFLECT(
  other::direction_light,
  field(direction, other::attr::serializable("Direction"), other::attr::tooltip("The way its light travels.")),
  field(color, other::attr::serializable("Color"), other::attr::color(), other::attr::clamp<float>(0.0f, 1.0f)))

OTHER_REFLECT(
  other::point_light_component,
  field(light, other::attr::serializable("Light")))

OTHER_REFLECT(
  other::direction_light_component,
  field(light, other::attr::serializable("Light")))

#endif  // OTHER_SCENE_OBJECT_LIGHT_COMPONENT_HPP