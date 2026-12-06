/**
 * \file object/sky_component.hpp
 * what a scene's sky is. the first one found in a scene says it, and a scene with none has
 * the environment's own (gpu::simulation_environment_buffer), which this begins as
 **/
#ifndef OTHER_SCENE_OBJECT_SKY_COMPONENT_HPP
#define OTHER_SCENE_OBJECT_SKY_COMPONENT_HPP

#include <glm/glm.hpp>

#include "serialization/reflection.hpp"

namespace other {

  struct sky_component {
    glm::vec3 zenith_color = { 0.2f, 0.38f, 0.72f };
    glm::vec3 horizon_color = { 0.72f, 0.8f, 0.88f };
    glm::vec3 ground_color = { 0.3f, 0.28f, 0.26f };
    /// from the sun's middle to its edge as it is drawn in the sky, in degrees
    float sun_size = 1.1459156f;
  };

}  // namespace other

OTHER_REFLECT(
  other::sky_component,
  field(zenith_color, other::attr::serializable("Zenith Color"), other::attr::color(), other::attr::clamp<float>(0.0f, 1.0f),
        other::attr::tooltip("The sky straight overhead. It lights what the sun does not reach, and shows in what is shiny.")),
  field(horizon_color, other::attr::serializable("Horizon Color"), other::attr::color(), other::attr::clamp<float>(0.0f, 1.0f),
        other::attr::tooltip("The sky where it meets the ground.")),
  field(ground_color, other::attr::serializable("Ground Color"), other::attr::color(), other::attr::clamp<float>(0.0f, 1.0f),
        other::attr::tooltip("What is below the horizon: the light that comes up from underneath.")),
  field(sun_size, other::attr::serializable("Sun Size"), other::attr::clamp<float>(0.05f, 30.0f),
        other::attr::tooltip("How large the sun is drawn in the sky: degrees from its middle to its edge. Where it is, its colour and its strength are the light's that is tagged 'sun'.")))

#endif  // OTHER_SCENE_OBJECT_SKY_COMPONENT_HPP
