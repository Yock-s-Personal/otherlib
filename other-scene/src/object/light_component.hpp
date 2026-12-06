/**
 * \file object/light_component.hpp
 **/
#ifndef OTHER_SCENE_OBJECT_LIGHT_COMPONENT_HPP
#define OTHER_SCENE_OBJECT_LIGHT_COMPONENT_HPP

#include "serialization/reflection.hpp"

#include "renderer/gpu_structs.hpp"

namespace other {

  /// a light's colour is its first three numbers: how strong it is, is intensity
  struct point_light {
    glm::vec3 position = { 0.f, 0.f, 0.f };
    glm::vec4 color = { 1.f, 1.f, 1.f, 1.f };
    float intensity = 1.f;
  };

  /// begins as the environment's own sun (gpu::simulation_environment_buffer), so that one
  ///  added and tagged the sun changes nothing until it is changed
  struct direction_light {
    /// towards the light, as the environment's sun direction is
    glm::vec3 direction = { 0.36f, 0.82f, 0.45f };
    glm::vec4 color = { 1.f, 0.95f, 0.86f, 1.f };
    float intensity = 1.6f;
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
  field(color, other::attr::serializable("Color"), other::attr::color(), other::attr::clamp<float>(0.0f, 1.0f),
        other::attr::tooltip("Its alpha is not read: Intensity says how strong it is.")),
  field(intensity, other::attr::serializable("Intensity"), other::attr::clamp<float>(0.0f, 100.0f), other::attr::tooltip("How strong it is: its colour is multiplied by this.")))

OTHER_REFLECT(
  other::direction_light,
  field(direction, other::attr::serializable("Direction To Light"),
        other::attr::tooltip("Towards the light, from anywhere in the scene: (0, 1, 0) is straight overhead. Its length does not matter, and (0, 0, 0) is read as the default sun's.")),
  field(color, other::attr::serializable("Color"), other::attr::color(), other::attr::clamp<float>(0.0f, 1.0f),
        other::attr::tooltip("Its alpha is not read: Intensity says how strong it is.")),
  field(intensity, other::attr::serializable("Intensity"), other::attr::clamp<float>(0.0f, 100.0f),
        other::attr::tooltip("How strong it is: its colour is multiplied by this. Tagged 'sun', it is the scene's sun, with the shadows and the sky's picture of it.")))

OTHER_REFLECT(
  other::point_light_component,
  field(light, other::attr::serializable("Light")))

OTHER_REFLECT(
  other::direction_light_component,
  field(light, other::attr::serializable("Light")))

#endif  // OTHER_SCENE_OBJECT_LIGHT_COMPONENT_HPP